#include "vey_fw.h"
#include "vey_fw_json.h"
#include "vey_fw_js.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        abort(); \
    } \
} while (0)

static void test_mem_and_utf8(void) {
    fw_arena *a = fw_arena_create(4096);
    CHK(a != NULL);
    char *s1 = fw_arena_strdup(a, "hello");
    char *s2 = fw_arena_strndup(a, "worldwide", 5);
    CHK(strcmp(s1, "hello") == 0);
    CHK(strcmp(s2, "world") == 0);
    void *big = fw_arena_alloc(a, 65536, 16);
    CHK(big != NULL && (((uintptr_t)big & 15) == 0));
    fw_arena_reset(a);
    fw_arena_destroy(a);

    fw_buf b;
    fw_buf_init(&b);
    fw_url_encode(&b, "a b/c&d=1", 9);
    CHK(strcmp(b.data, "a%20b%2Fc%26d%3D1") == 0);
    fw_buf_clear(&b);
    fw_html_decode(&b, "A &amp; B &lt;3&#39; &#x41;", 28);
    CHK(strcmp(b.data, "A & B <3' A") == 0);
    fw_buf_clear(&b);
    fw_xml_escape(&b, "<\"&'>", 5);
    CHK(strcmp(b.data, "&lt;&quot;&amp;&apos;&gt;") == 0);
    fw_buf_free(&b);

    uint32_t cp = 0;
    const char *u = "\xD0\x9F\xF0\x9F\x8E\xB5"; /* П + 🎵 */
    size_t k = fw_utf8_decode(u, strlen(u), &cp);
    CHK(k == 2 && cp == 0x041F);
    k = fw_utf8_decode(u + 2, strlen(u) - 2, &cp);
    CHK(k == 4 && cp == 0x1F3B5);
}

static void test_map(void) {
    fw_map m;
    fw_map_init(&m);
    for (int i = 0; i < 200; i++) {
        char key[32];
        snprintf(key, sizeof(key), "k-%d", i);
        CHK(fw_map_set(&m, key, strlen(key), (void *)(uintptr_t)(i + 1)));
    }
    CHK(m.count == 200);
    for (int i = 0; i < 200; i++) {
        char key[32];
        snprintf(key, sizeof(key), "k-%d", i);
        CHK((uintptr_t)fw_map_get(&m, key, strlen(key)) == (uintptr_t)(i + 1));
    }
    CHK(fw_map_del(&m, "k-42", 4));
    CHK(fw_map_get(&m, "k-42", 4) == NULL);
    CHK(m.count == 199);
    fw_map_free(&m);
}

static void test_crypto(void) {
    uint8_t sha1[20], sha256[32], md5[16];
    fw_sha1("abc", 3, sha1);
    fw_buf hx;
    fw_buf_init(&hx);
    fw_hex_encode(&hx, sha1, 20, false);
    CHK(strcmp(hx.data, "a9993e364706816aba3e25717850c26c9cd0d89d") == 0);

    fw_buf_clear(&hx);
    fw_sha256("abc", 3, sha256);
    fw_hex_encode(&hx, sha256, 32, false);
    CHK(strcmp(hx.data, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);

    fw_buf_clear(&hx);
    fw_md5("abc", 3, md5);
    fw_hex_encode(&hx, md5, 16, false);
    CHK(strcmp(hx.data, "900150983cd24fb0d6963f7d28e17f72") == 0);
    fw_buf_free(&hx);

    fw_buf b64, dec;
    fw_buf_init(&b64);
    fw_buf_init(&dec);
    CHK(fw_base64_encode(&b64, (const uint8_t *)"hello?", 6, true, false));
    CHK(strcmp(b64.data, "aGVsbG8_") == 0);
    CHK(fw_base64_decode(&dec, b64.data, b64.len));
    CHK(dec.len == 6 && memcmp(dec.data, "hello?", 6) == 0);
    fw_buf_free(&b64);
    fw_buf_free(&dec);
}

typedef struct thread_test_ctx {
    fw_mutex mu;
    fw_atomic_int sum;
} thread_test_ctx;

static int worker_fn(void *arg) {
    thread_test_ctx *c = (thread_test_ctx *)arg;
    for (int i = 0; i < 1000; i++) {
        fw_atomic_fetch_add_int(&c->sum, 1);
    }
    return 0;
}

static void test_threads(void) {
    thread_test_ctx ctx;
    CHK(fw_mutex_init(&ctx.mu) == FW_OK);
    fw_atomic_store_int(&ctx.sum, 0);
    fw_thread th[4];
    for (int i = 0; i < 4; i++) CHK(fw_thread_start(&th[i], worker_fn, &ctx) == FW_OK);
    for (int i = 0; i < 4; i++) fw_thread_join(&th[i]);
    CHK(fw_atomic_load_int(&ctx.sum) == 4000);
    fw_mutex_deinit(&ctx.mu);
}

static int g_mock_calls = 0;
static fw_status mock_transport(void *user, const fw_http_request *req, fw_http_response *resp,
                                fw_http_chunk_fn stream_cb, void *stream_user) {
    (void)user; (void)req; (void)stream_cb; (void)stream_user;
    g_mock_calls++;
    if (g_mock_calls == 1) {
        resp->http_code = 429;
        resp->retry_after_ms = 10;
        resp->status = FW_OK;
        return FW_OK;
    }
    resp->http_code = 200;
    fw_buf_puts(&resp->body, "{\"ok\":true}");
    resp->status = FW_OK;
    return FW_OK;
}

static void test_http_mock_and_json(void) {
    fw_http_config cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.custom_transport = mock_transport;
    fw_http_client *hc = fw_http_create(&cfg);
    CHK(hc != NULL);
    fw_http_request req;
    memset(&req, 0, sizeof(req));
    req.url = "https://example.invalid/test";
    req.max_retries = 2;
    fw_http_response resp;
    memset(&resp, 0, sizeof(resp));
    CHK(fw_http_exec(hc, &req, &resp) == FW_OK);
    CHK(resp.http_code == 200 && g_mock_calls == 2);

    yyjson_doc *doc = yyjson_read(resp.body.data, resp.body.len, 0);
    CHK(doc != NULL);
    bool ok = false;
    CHK(fw_json_bool(yyjson_doc_get_root(doc), "ok", &ok) && ok);
    yyjson_doc_free(doc);
    fw_http_response_free(&resp);
    fw_http_destroy(hc);
}

static void test_js(void) {
    fw_js_config cfg = { 0, 0, 1000 };
    fw_js_vm *vm = fw_js_create(&cfg);
    CHK(vm != NULL);
    char *out = NULL;
    char err[128];
    const char *src = "((x) => ({ doubled: x * 2 }))(21)";
    fw_status st = fw_js_eval(vm, src, strlen(src), "test.js", &out, err, sizeof(err));
    if (st != FW_OK) fprintf(stderr, "js err (%d): %s\n", (int)st, err);
    CHK(st == FW_OK && out != NULL);
    CHK(strcmp(out, "{\"doubled\":42}") == 0);
    free(out);
    fw_js_destroy(vm);
}

int main(void) {
    printf("[1] mem\n"); fflush(stdout);
    test_mem_and_utf8();
    printf("[2] map\n"); fflush(stdout);
    test_map();
    printf("[3] crypto\n"); fflush(stdout);
    test_crypto();
    printf("[4] threads\n"); fflush(stdout);
    test_threads();
    printf("[5] http\n"); fflush(stdout);
    test_http_mock_and_json();
    printf("[6] js\n"); fflush(stdout);
    test_js();
    printf("test_vey_fw: ALL PASSED\n");
    return 0;
}
