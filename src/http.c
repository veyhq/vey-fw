#include "vey_fw.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

#if defined(VEY_FW_WITH_HTTP)
#  include <curl/curl.h>
#endif

struct fw_http_client {
    fw_http_config cfg;
    char          *default_ua;
};

#if defined(VEY_FW_WITH_HTTP)
static fw_atomic_int g_curl_state = 0; /* 0=uninit, 1=initing, 2=ready */

static void ensure_curl_global(void) {
    for (;;) {
        int s = fw_atomic_load_int(&g_curl_state);
        if (s == 2) return;
        if (s == 0 && fw_atomic_exchange_int(&g_curl_state, 1) == 0) {
            curl_global_init(CURL_GLOBAL_DEFAULT);
            fw_atomic_store_int(&g_curl_state, 2);
            return;
        }
        fw_sleep_ms(1);
    }
}
#endif

fw_http_client *fw_http_create(const fw_http_config *cfg) {
#if defined(VEY_FW_WITH_HTTP)
    ensure_curl_global();
#endif
    fw_http_client *c = (fw_http_client *)calloc(1, sizeof(*c));
    if (!c) return NULL;
    if (cfg) c->cfg = *cfg;
    if (c->cfg.default_timeout_ms == 0) c->cfg.default_timeout_ms = 8000;
    if (c->cfg.default_connect_ms == 0) c->cfg.default_connect_ms = 3000;
    if (c->cfg.default_max_body == 0) c->cfg.default_max_body = 2 * 1024 * 1024;
    if (c->cfg.default_user_agent && c->cfg.default_user_agent[0]) {
        c->default_ua = fw_strdup(c->cfg.default_user_agent);
    } else {
        c->default_ua = fw_strdup(
            "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
            "(KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36");
    }
    if (!c->default_ua) {
        free(c);
        return NULL;
    }
    return c;
}

void fw_http_destroy(fw_http_client *c) {
    if (!c) return;
    free(c->default_ua);
    free(c);
}

void fw_http_response_free(fw_http_response *r) {
    if (!r) return;
    free(r->content_type);
    r->content_type = NULL;
    fw_buf_free(&r->body);
}

#if defined(VEY_FW_WITH_HTTP)
typedef struct curl_write_ctx {
    fw_http_response *resp;
    size_t            max_body;
    bool              too_large;
    fw_http_chunk_fn  stream_cb;
    void             *stream_user;
    bool              aborted_by_sink;
    const fw_atomic_int *cancel_flag;
    uint32_t          retry_after_ms;
    char             *content_type;
} curl_write_ctx;

static size_t on_curl_write(char *ptr, size_t size, size_t nmemb, void *userdata) {
    curl_write_ctx *ctx = (curl_write_ctx *)userdata;
    if (ctx->cancel_flag && fw_atomic_load_int(ctx->cancel_flag) != 0) {
        return 0;
    }
    size_t total = size * nmemb;
    if (total == 0) return 0;
    if (ctx->stream_cb) {
        if (!ctx->stream_cb(ptr, total, ctx->stream_user)) {
            ctx->aborted_by_sink = true;
            return 0;
        }
        return total;
    }
    if (ctx->max_body > 0 && ctx->resp->body.len + total > ctx->max_body) {
        ctx->too_large = true;
        return 0;
    }
    if (!fw_buf_append(&ctx->resp->body, ptr, total)) {
        return 0;
    }
    return total;
}

static size_t on_curl_header(char *buffer, size_t size, size_t nitems, void *userdata) {
    curl_write_ctx *ctx = (curl_write_ctx *)userdata;
    size_t total = size * nitems;
    if (total > 12 && fw_strncasecmp(buffer, "Retry-After:", 12) == 0) {
        const char *p = buffer + 12;
        const char *end = buffer + total;
        while (p < end && (*p == ' ' || *p == '\t')) p++;
        uint64_t secs = 0;
        bool any = false;
        while (p < end && isdigit((unsigned char)*p)) {
            secs = secs * 10 + (uint64_t)(*p - '0');
            any = true;
            p++;
        }
        if (any) {
            if (secs > 5) secs = 5;
            ctx->retry_after_ms = (uint32_t)(secs * 1000ULL);
        }
    } else if (total > 13 && fw_strncasecmp(buffer, "Content-Type:", 13) == 0) {
        const char *p = buffer + 13;
        const char *end = buffer + total;
        while (p < end && (*p == ' ' || *p == '\t')) p++;
        while (end > p && (end[-1] == '\r' || end[-1] == '\n' || end[-1] == ' ')) end--;
        free(ctx->content_type);
        ctx->content_type = fw_strndup(p, (size_t)(end - p));
    }
    return total;
}

static int on_curl_xferinfo(void *clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow) {
    (void)dltotal; (void)dlnow; (void)ultotal; (void)ulnow;
    curl_write_ctx *ctx = (curl_write_ctx *)clientp;
    if (ctx->cancel_flag && fw_atomic_load_int(ctx->cancel_flag) != 0) {
        return 1; /* abort transfer */
    }
    return 0;
}

static fw_status curl_perform_once(
    fw_http_client *c,
    const fw_http_request *req,
    fw_http_response *resp,
    fw_http_chunk_fn stream_cb,
    void *stream_user
) {
    memset(resp, 0, sizeof(*resp));
    fw_buf_init(&resp->body);

    if (req->cancel_flag && fw_atomic_load_int(req->cancel_flag) != 0) {
        resp->status = FW_ERR_CANCELLED;
        snprintf(resp->error, sizeof(resp->error), "cancelled");
        return FW_ERR_CANCELLED;
    }

    CURL *curl = curl_easy_init();
    if (!curl) {
        resp->status = FW_ERR_OOM;
        return FW_ERR_OOM;
    }

    curl_write_ctx wctx;
    memset(&wctx, 0, sizeof(wctx));
    wctx.resp = resp;
    wctx.max_body = req->max_body ? req->max_body : c->cfg.default_max_body;
    wctx.stream_cb = stream_cb;
    wctx.stream_user = stream_user;
    wctx.cancel_flag = req->cancel_flag;

    curl_easy_setopt(curl, CURLOPT_URL, req->url);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 8L);
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, ""); /* gzip/deflate */
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT,
        (req->user_agent && req->user_agent[0]) ? req->user_agent : c->default_ua);

    long timeout_ms = (long)(req->timeout_ms ? req->timeout_ms : c->cfg.default_timeout_ms);
    long connect_ms = (long)(req->connect_ms ? req->connect_ms : c->cfg.default_connect_ms);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, timeout_ms);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, connect_ms);

    if (req->method && fw_strcasecmp(req->method, "POST") == 0) {
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, req->body ? req->body : "");
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)req->body_len);
    } else if (req->method && fw_strcasecmp(req->method, "HEAD") == 0) {
        curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
    } else if (req->method && fw_strcasecmp(req->method, "GET") != 0) {
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, req->method);
        if (req->body && req->body_len > 0) {
            curl_easy_setopt(curl, CURLOPT_POSTFIELDS, req->body);
            curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)req->body_len);
        }
    }

    struct curl_slist *hdrs = NULL;
    for (size_t i = 0; i < req->header_count; i++) {
        if (!req->headers[i].name || !req->headers[i].value) continue;
        fw_buf line;
        fw_buf_init(&line);
        fw_buf_printf(&line, "%s: %s", req->headers[i].name, req->headers[i].value);
        if (line.data) hdrs = curl_slist_append(hdrs, line.data);
        fw_buf_free(&line);
    }
    if (hdrs) curl_easy_setopt(curl, CURLOPT_HTTPHEADER, hdrs);

    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, on_curl_write);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &wctx);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, on_curl_header);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &wctx);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, on_curl_xferinfo);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &wctx);

    CURLcode rc = curl_easy_perform(curl);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    resp->http_code = (int)code;
    resp->retry_after_ms = wctx.retry_after_ms;
    resp->content_type = wctx.content_type;

    if (hdrs) curl_slist_free_all(hdrs);
    curl_easy_cleanup(curl);

    if (wctx.too_large) {
        resp->status = FW_ERR_TOO_LARGE;
        snprintf(resp->error, sizeof(resp->error), "response exceeds size limit");
        fw_buf_free(&resp->body);
        return FW_ERR_TOO_LARGE;
    }
    if (wctx.aborted_by_sink) {
        resp->status = FW_ERR_CANCELLED;
        return FW_ERR_CANCELLED;
    }
    if (req->cancel_flag && fw_atomic_load_int(req->cancel_flag) != 0) {
        resp->status = FW_ERR_CANCELLED;
        snprintf(resp->error, sizeof(resp->error), "cancelled");
        fw_buf_free(&resp->body);
        return FW_ERR_CANCELLED;
    }
    if (rc == CURLE_OPERATION_TIMEDOUT) {
        resp->status = FW_ERR_TIMEOUT;
        snprintf(resp->error, sizeof(resp->error), "%s", curl_easy_strerror(rc));
        return FW_ERR_TIMEOUT;
    }
    if (rc != CURLE_OK) {
        resp->status = FW_ERR_NET;
        snprintf(resp->error, sizeof(resp->error), "%s", curl_easy_strerror(rc));
        return FW_ERR_NET;
    }
    resp->status = FW_OK;
    return FW_OK;
}
#endif

static fw_status exec_with_retry(
    fw_http_client *c,
    const fw_http_request *req,
    fw_http_response *resp,
    fw_http_chunk_fn stream_cb,
    void *stream_user
) {
    if (!c || !req || !req->url || !resp) return FW_ERR_INVALID;
    int max_attempts = (req->max_retries > 0) ? (req->max_retries + 1) : 1;
    fw_status st = FW_ERR_UNSUPPORTED;

    for (int attempt = 0; attempt < max_attempts; attempt++) {
        if (c->cfg.custom_transport) {
            memset(resp, 0, sizeof(*resp));
            fw_buf_init(&resp->body);
            st = c->cfg.custom_transport(c->cfg.transport_user, req, resp, stream_cb, stream_user);
        } else {
#if defined(VEY_FW_WITH_HTTP)
            st = curl_perform_once(c, req, resp, stream_cb, stream_user);
#else
            (void)stream_cb; (void)stream_user;
            memset(resp, 0, sizeof(*resp));
            fw_buf_init(&resp->body);
            resp->status = FW_ERR_UNSUPPORTED;
            return FW_ERR_UNSUPPORTED;
#endif
        }

        if (attempt + 1 >= max_attempts) break;
        if (req->cancel_flag && fw_atomic_load_int(req->cancel_flag) != 0) break;

        bool retryable_http = (st == FW_OK && (resp->http_code == 429 || resp->http_code >= 500));
        bool retryable_net  = (st == FW_ERR_NET || st == FW_ERR_TIMEOUT);
        if (!retryable_http && !retryable_net) break;

        uint32_t wait_ms = (resp->http_code == 429 && resp->retry_after_ms > 0)
            ? resp->retry_after_ms
            : (uint32_t)(300u << attempt);
        if (wait_ms > 5000u) wait_ms = 5000u;
        fw_http_response_free(resp);
        fw_sleep_ms(wait_ms);
    }
    return st;
}

fw_status fw_http_exec(fw_http_client *c, const fw_http_request *req, fw_http_response *resp) {
    return exec_with_retry(c, req, resp, NULL, NULL);
}

fw_status fw_http_stream(fw_http_client *c, const fw_http_request *req, fw_http_chunk_fn cb, void *user, fw_http_response *meta_resp) {
    if (!cb) return FW_ERR_INVALID;
    fw_http_response local;
    fw_http_response *target = meta_resp ? meta_resp : &local;
    fw_status st = exec_with_retry(c, req, target, cb, user);
    if (!meta_resp) fw_http_response_free(&local);
    return st;
}
