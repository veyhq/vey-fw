#include "vey_fw_server.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  ifdef _MSC_VER
#    pragma comment(lib, "ws2_32.lib")
#  endif
typedef SOCKET sock_t;
#  define SOCK_INVALID INVALID_SOCKET
#  define sock_close closesocket
static bool g_wsa_init = false;
static void ensure_net_init(void) {
    if (!g_wsa_init) {
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
        g_wsa_init = true;
    }
}
#else
#  include <arpa/inet.h>
#  include <netinet/in.h>
#  include <sys/socket.h>
#  include <unistd.h>
typedef int sock_t;
#  define SOCK_INVALID (-1)
#  define sock_close close
static void ensure_net_init(void) {}
#endif

/* ---------------------------------------------------------------- helpers */

void fw_http_srv_resp_init(fw_http_srv_resp *resp) {
    if (!resp) return;
    memset(resp, 0, sizeof(*resp));
    resp->status_code = 200;
    resp->content_type = "application/json";
    fw_buf_init(&resp->body);
    fw_buf_init(&resp->extra_headers);
}

void fw_http_srv_resp_free(fw_http_srv_resp *resp) {
    if (!resp) return;
    fw_buf_free(&resp->body);
    fw_buf_free(&resp->extra_headers);
    memset(resp, 0, sizeof(*resp));
}

void fw_http_srv_resp_set_json(fw_http_srv_resp *resp, int status, const char *json_str) {
    if (!resp) return;
    resp->status_code = status;
    resp->content_type = "application/json; charset=utf-8";
    fw_buf_clear(&resp->body);
    fw_buf_puts(&resp->body, json_str ? json_str : "{}");
}

void fw_http_srv_resp_set_error(fw_http_srv_resp *resp, int status, const char *error_msg) {
    if (!resp) return;
    resp->status_code = status;
    resp->content_type = "application/json; charset=utf-8";
    fw_buf_clear(&resp->body);
    fw_buf_puts(&resp->body, "{\"error\":\"");
    if (error_msg) {
        for (const char *p = error_msg; *p; p++) {
            if (*p == '"' || *p == '\\') fw_buf_putc(&resp->body, '\\');
            if (*p == '\n') fw_buf_puts(&resp->body, "\\n");
            else if (*p == '\r') fw_buf_puts(&resp->body, "\\r");
            else fw_buf_putc(&resp->body, *p);
        }
    }
    fw_buf_puts(&resp->body, "\"}");
}

void fw_http_srv_resp_add_header(fw_http_srv_resp *resp, const char *key, const char *val) {
    if (!resp || !key || !val) return;
    fw_buf_printf(&resp->extra_headers, "%s: %s\r\n", key, val);
}

static const char *guess_mime_type(const char *path) {
    if (!path) return "application/octet-stream";
    const char *ext = strrchr(path, '.');
    if (!ext) return "application/octet-stream";
    if (fw_strcasecmp(ext, ".html") == 0 || fw_strcasecmp(ext, ".htm") == 0) return "text/html; charset=utf-8";
    if (fw_strcasecmp(ext, ".js") == 0 || fw_strcasecmp(ext, ".mjs") == 0) return "application/javascript; charset=utf-8";
    if (fw_strcasecmp(ext, ".css") == 0) return "text/css; charset=utf-8";
    if (fw_strcasecmp(ext, ".json") == 0) return "application/json; charset=utf-8";
    if (fw_strcasecmp(ext, ".wasm") == 0) return "application/wasm";
    if (fw_strcasecmp(ext, ".svg") == 0) return "image/svg+xml";
    if (fw_strcasecmp(ext, ".png") == 0) return "image/png";
    if (fw_strcasecmp(ext, ".jpg") == 0 || fw_strcasecmp(ext, ".jpeg") == 0) return "image/jpeg";
    if (fw_strcasecmp(ext, ".ogg") == 0 || fw_strcasecmp(ext, ".opus") == 0) return "audio/ogg; codecs=opus";
    if (fw_strcasecmp(ext, ".mp4") == 0) return "video/mp4";
    if (fw_strcasecmp(ext, ".webm") == 0) return "audio/webm";
    return "application/octet-stream";
}

bool fw_http_srv_resp_serve_file(fw_http_srv_resp *resp, const char *file_path,
                                 const fw_http_srv_req *req) {
    if (!resp || !file_path) return false;
    FILE *f = fopen(file_path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    if (fsize < 0) { fclose(f); return false; }
    size_t total = (size_t)fsize;

    size_t start = 0;
    size_t end = total ? total - 1 : 0;
    bool is_range = false;

    const char *range_hdr = fw_http_srv_req_header(req, "Range");
    if (range_hdr && strncmp(range_hdr, "bytes=", 6) == 0 && total > 0) {
        const char *dash = strchr(range_hdr + 6, '-');
        if (dash) {
            unsigned long long s_val = 0, e_val = 0;
            if (dash > range_hdr + 6) {
                s_val = strtoull(range_hdr + 6, NULL, 10);
                if (dash[1]) e_val = strtoull(dash + 1, NULL, 10);
                else e_val = total - 1;
            } else if (dash[1]) {
                unsigned long long suffix = strtoull(dash + 1, NULL, 10);
                s_val = suffix <= total ? total - (size_t)suffix : 0;
                e_val = total - 1;
            }
            if (s_val <= e_val && e_val < total) {
                start = (size_t)s_val;
                end = (size_t)e_val;
                is_range = true;
            }
        }
    }

    size_t len = total ? (end - start + 1) : 0;
    fseek(f, (long)start, SEEK_SET);
    char *buf = (char *)malloc(len ? len : 1);
    if (!buf) { fclose(f); return false; }
    size_t read_bytes = len ? fread(buf, 1, len, f) : 0;
    fclose(f);

    resp->status_code = is_range ? 206 : 200;
    resp->content_type = guess_mime_type(file_path);
    fw_buf_clear(&resp->body);
    if (read_bytes > 0) fw_buf_append(&resp->body, buf, read_bytes);
    free(buf);

    fw_http_srv_resp_add_header(resp, "Accept-Ranges", "bytes");
    if (is_range) {
        char cr_buf[128];
        snprintf(cr_buf, sizeof(cr_buf), "bytes %zu-%zu/%zu", start, end, total);
        fw_http_srv_resp_add_header(resp, "Content-Range", cr_buf);
    }
    return true;
}

const char *fw_http_srv_req_header(const fw_http_srv_req *req, const char *name) {
    if (!req || !name) return NULL;
    for (size_t i = 0; i < req->header_count; i++) {
        if (fw_strcasecmp(req->header_keys[i], name) == 0) return req->header_vals[i];
    }
    return NULL;
}

char *fw_http_srv_req_query_param(const fw_http_srv_req *req, const char *name) {
    if (!req || !req->query || !name) return NULL;
    size_t nlen = strlen(name);
    const char *p = req->query;
    while (*p) {
        const char *amp = strchr(p, '&');
        size_t slen = amp ? (size_t)(amp - p) : strlen(p);
        const char *eq = memchr(p, '=', slen);
        if (eq && (size_t)(eq - p) == nlen && memcmp(p, name, nlen) == 0) {
            const char *v = eq + 1;
            size_t vlen = slen - nlen - 1;
            fw_buf tmp; fw_buf_init(&tmp);
            for (size_t i = 0; i < vlen; i++) fw_buf_putc(&tmp, v[i] == '+' ? ' ' : v[i]);
            fw_buf dec; fw_buf_init(&dec);
            fw_url_decode(&dec, tmp.data ? tmp.data : "", tmp.len);
            fw_buf_free(&tmp);
            return fw_buf_take(&dec, NULL);
        }
        if (!amp) break;
        p = amp + 1;
    }
    return NULL;
}

static void req_free(fw_http_srv_req *req) {
    if (!req) return;
    free(req->method);
    free(req->path);
    free(req->query);
    for (size_t i = 0; i < req->header_count; i++) {
        free(req->header_keys[i]);
        free(req->header_vals[i]);
    }
    free(req->header_keys);
    free(req->header_vals);
    memset(req, 0, sizeof(*req));
}

static const char *status_text(int code) {
    switch (code) {
        case 200: return "OK";
        case 201: return "Created";
        case 204: return "No Content";
        case 206: return "Partial Content";
        case 301: return "Moved Permanently";
        case 302: return "Found";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 413: return "Payload Too Large";
        case 500: return "Internal Server Error";
        case 502: return "Bad Gateway";
        case 503: return "Service Unavailable";
        default:  return "OK";
    }
}

static bool send_all(sock_t s, const void *data, size_t len) {
    const char *p = (const char *)data;
    size_t sent = 0;
    while (sent < len) {
        int chunk = (len - sent) > 65536 ? 65536 : (int)(len - sent);
        int n = send(s, p + sent, chunk, 0);
        if (n <= 0) return false;
        sent += (size_t)n;
    }
    return true;
}

/* ---------------------------------------------------------------- connection */

struct fw_http_server {
    sock_t             listen_fd;
    uint16_t           port;
    fw_http_handler_fn handler;
    void              *user;
    fw_atomic_int      running;
    fw_thread          accept_thread;
};

typedef struct conn_arg {
    fw_http_server *srv;
    sock_t          fd;
} conn_arg;

static void handle_connection(fw_http_server *srv, sock_t fd) {
    /* Read headers up to \r\n\r\n (cap 64 KiB for headers, 4 MiB for body) */
    fw_buf raw;
    fw_buf_init(&raw);
    char tmp[4096];
    char *hdr_end = NULL;
    size_t hdr_len = 0;

    while (raw.len < 65536) {
        int n = recv(fd, tmp, sizeof(tmp), 0);
        if (n <= 0) { fw_buf_free(&raw); return; }
        if (!fw_buf_append(&raw, tmp, (size_t)n)) { fw_buf_free(&raw); return; }
        if (raw.len >= 4) {
            hdr_end = strstr(raw.data, "\r\n\r\n");
            if (hdr_end) {
                hdr_len = (size_t)(hdr_end - raw.data) + 4;
                break;
            }
        }
    }
    if (!hdr_end) { fw_buf_free(&raw); return; }

    /* Parse request line */
    fw_http_srv_req req;
    memset(&req, 0, sizeof(req));
    char *line_end = strstr(raw.data, "\r\n");
    if (!line_end || line_end > hdr_end) { fw_buf_free(&raw); return; }

    char *sp1 = memchr(raw.data, ' ', (size_t)(line_end - raw.data));
    char *sp2 = sp1 ? memchr(sp1 + 1, ' ', (size_t)(line_end - (sp1 + 1))) : NULL;
    if (!sp1 || !sp2) { fw_buf_free(&raw); return; }

    req.method = fw_strndup(raw.data, (size_t)(sp1 - raw.data));
    size_t target_len = (size_t)(sp2 - (sp1 + 1));
    char *qmark = memchr(sp1 + 1, '?', target_len);
    if (qmark) {
        req.path = fw_strndup(sp1 + 1, (size_t)(qmark - (sp1 + 1)));
        req.query = fw_strndup(qmark + 1, target_len - (size_t)(qmark - (sp1 + 1)) - 1);
    } else {
        req.path = fw_strndup(sp1 + 1, target_len);
    }

    /* Parse headers */
    size_t content_length = 0;
    char *cur = line_end + 2;
    while (cur < hdr_end) {
        char *next = strstr(cur, "\r\n");
        if (!next || next == cur) break;
        char *colon = memchr(cur, ':', (size_t)(next - cur));
        if (colon) {
            char *k = fw_strndup(cur, (size_t)(colon - cur));
            const char *vs = colon + 1;
            while (vs < next && (*vs == ' ' || *vs == '\t')) vs++;
            char *v = fw_strndup(vs, (size_t)(next - vs));
            if (k && v) {
                char **nk = (char **)realloc(req.header_keys, (req.header_count + 1) * sizeof(char *));
                char **nv = (char **)realloc(req.header_vals, (req.header_count + 1) * sizeof(char *));
                if (nk && nv) {
                    req.header_keys = nk;
                    req.header_vals = nv;
                    req.header_keys[req.header_count] = k;
                    req.header_vals[req.header_count] = v;
                    req.header_count++;
                    if (fw_strcasecmp(k, "Content-Length") == 0) {
                        content_length = (size_t)strtoull(v, NULL, 10);
                    }
                } else {
                    free(k); free(v);
                }
            } else {
                free(k); free(v);
            }
        }
        cur = next + 2;
    }

    /* Read remaining body bytes if Content-Length specified */
    const size_t MAX_BODY = 4 * 1024 * 1024;
    if (content_length > MAX_BODY) {
        const char *r413 = "HTTP/1.1 413 Payload Too Large\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        send_all(fd, r413, strlen(r413));
        req_free(&req);
        fw_buf_free(&raw);
        return;
    }
    while (raw.len - hdr_len < content_length) {
        size_t need = content_length - (raw.len - hdr_len);
        int to_read = need > sizeof(tmp) ? (int)sizeof(tmp) : (int)need;
        int n = recv(fd, tmp, to_read, 0);
        if (n <= 0) break;
        if (!fw_buf_append(&raw, tmp, (size_t)n)) break;
    }
    req.body = raw.data + hdr_len;
    req.body_len = raw.len > hdr_len ? (raw.len - hdr_len) : 0;

    /* Dispatch */
    fw_http_srv_resp resp;
    fw_http_srv_resp_init(&resp);
    if (srv->handler) {
        srv->handler(&req, &resp, srv->user);
    } else {
        fw_http_srv_resp_set_error(&resp, 404, "not found");
    }

    /* Write HTTP/1.1 response */
    fw_buf wire;
    fw_buf_init(&wire);
    fw_buf_printf(&wire,
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Access-Control-Allow-Methods: GET, POST, PUT, DELETE, OPTIONS\r\n"
        "Access-Control-Allow-Headers: Content-Type, Authorization\r\n"
        "Connection: close\r\n",
        resp.status_code, status_text(resp.status_code),
        resp.content_type ? resp.content_type : "application/octet-stream",
        resp.body.len);
    if (resp.extra_headers.len > 0) {
        fw_buf_append(&wire, resp.extra_headers.data, resp.extra_headers.len);
    }
    fw_buf_puts(&wire, "\r\n");

    send_all(fd, wire.data, wire.len);
    if (resp.body.len > 0 && resp.body.data) {
        send_all(fd, resp.body.data, resp.body.len);
    }

    fw_buf_free(&wire);
    fw_http_srv_resp_free(&resp);
    req_free(&req);
    fw_buf_free(&raw);
}

static int accept_loop(void *arg) {
    fw_http_server *srv = (fw_http_server *)arg;
    while (fw_atomic_load_int(&srv->running)) {
        struct sockaddr_in client_addr;
        socklen_t addr_len = sizeof(client_addr);
        sock_t cfd = accept(srv->listen_fd, (struct sockaddr *)&client_addr, &addr_len);
        if (cfd == SOCK_INVALID) {
            if (!fw_atomic_load_int(&srv->running)) break;
            fw_sleep_ms(5);
            continue;
        }
        handle_connection(srv, cfd);
        sock_close(cfd);
    }
    return 0;
}

/* ---------------------------------------------------------------- lifecycle */

fw_http_server *fw_http_server_create(const char *host, uint16_t port,
                                      fw_http_handler_fn handler, void *user) {
    ensure_net_init();
    sock_t fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd == SOCK_INVALID) return NULL;

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (!host || !host[0] || strcmp(host, "0.0.0.0") == 0) {
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
    } else {
        inet_pton(AF_INET, host, &addr.sin_addr);
    }

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        sock_close(fd);
        return NULL;
    }
    if (listen(fd, 64) != 0) {
        sock_close(fd);
        return NULL;
    }

    struct sockaddr_in bound;
    socklen_t blen = sizeof(bound);
    if (getsockname(fd, (struct sockaddr *)&bound, &blen) != 0) {
        sock_close(fd);
        return NULL;
    }

    fw_http_server *srv = (fw_http_server *)calloc(1, sizeof(*srv));
    if (!srv) {
        sock_close(fd);
        return NULL;
    }
    srv->listen_fd = fd;
    srv->port = ntohs(bound.sin_port);
    srv->handler = handler;
    srv->user = user;
    fw_atomic_store_int(&srv->running, 0);
    return srv;
}

fw_status fw_http_server_start(fw_http_server *srv) {
    if (!srv) return FW_ERR_INVALID;
    if (fw_atomic_exchange_int(&srv->running, 1) != 0) return FW_OK;
    return fw_thread_start(&srv->accept_thread, accept_loop, srv);
}

void fw_http_server_stop(fw_http_server *srv) {
    if (!srv) return;
    if (fw_atomic_exchange_int(&srv->running, 0) == 0) return;
    if (srv->listen_fd != SOCK_INVALID) {
        sock_close(srv->listen_fd);
        srv->listen_fd = SOCK_INVALID;
    }
    if (srv->accept_thread.impl) {
        fw_thread_join(&srv->accept_thread);
    }
}

void fw_http_server_destroy(fw_http_server *srv) {
    if (!srv) return;
    fw_http_server_stop(srv);
    if (srv->listen_fd != SOCK_INVALID) {
        sock_close(srv->listen_fd);
    }
    free(srv);
}

uint16_t fw_http_server_port(const fw_http_server *srv) {
    return srv ? srv->port : 0;
}
