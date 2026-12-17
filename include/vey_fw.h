#ifndef VEY_FW_H
#define VEY_FW_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------- status */
typedef enum fw_status {
    FW_OK = 0,
    FW_ERR_INVALID = -1,
    FW_ERR_OOM = -2,
    FW_ERR_IO = -3,
    FW_ERR_NET = -4,
    FW_ERR_HTTP = -5,
    FW_ERR_TIMEOUT = -6,
    FW_ERR_CANCELLED = -7,
    FW_ERR_PARSE = -8,
    FW_ERR_TOO_LARGE = -9,
    FW_ERR_NOT_FOUND = -10,
    FW_ERR_UNSUPPORTED = -11
} fw_status;

const char *fw_status_str(fw_status st);

/* --------------------------------------------------------------- alloc / arena */
typedef struct fw_arena fw_arena;

fw_arena *fw_arena_create(size_t initial_block_bytes);
void      fw_arena_destroy(fw_arena *a);
void      fw_arena_reset(fw_arena *a);
void     *fw_arena_alloc(fw_arena *a, size_t size, size_t align);
char     *fw_arena_strdup(fw_arena *a, const char *s);
char     *fw_arena_strndup(fw_arena *a, const char *s, size_t n);

/* --------------------------------------------------------------- string/buf */
typedef struct fw_buf {
    char  *data;
    size_t len;
    size_t cap;
} fw_buf;

void   fw_buf_init(fw_buf *b);
void   fw_buf_free(fw_buf *b);
void   fw_buf_clear(fw_buf *b);
bool   fw_buf_reserve(fw_buf *b, size_t additional);
bool   fw_buf_append(fw_buf *b, const void *ptr, size_t len);
bool   fw_buf_puts(fw_buf *b, const char *s);
bool   fw_buf_putc(fw_buf *b, char c);
bool   fw_buf_printf(fw_buf *b, const char *fmt, ...);
char  *fw_buf_take(fw_buf *b, size_t *out_len); /* caller free()s; resets buf */

/* String helpers (ASCII/UTF-8 safe) */
char  *fw_strdup(const char *s);
char  *fw_strndup(const char *s, size_t n);
int    fw_strcasecmp(const char *a, const char *b);
int    fw_strncasecmp(const char *a, const char *b, size_t n);
const char *fw_strcasestr(const char *haystack, const char *needle);
char  *fw_trim_inplace(char *s);
bool   fw_url_encode(fw_buf *out, const char *s, size_t len);
bool   fw_url_decode(fw_buf *out, const char *s, size_t len);
void   fw_xml_escape(fw_buf *out, const char *s, size_t len);
void   fw_html_decode(fw_buf *out, const char *s, size_t len);

/* UTF-8 codec (returns bytes consumed 1..4, 0 on NUL) */
size_t fw_utf8_decode(const char *s, size_t len, uint32_t *out_cp);
size_t fw_utf8_encode(uint32_t cp, char out[4]);

/* --------------------------------------------------------------- flat map */
/* Open-addressed string -> uint64/ptr map (FNV-1a 64-bit) */
typedef struct fw_map_slot fw_map_slot;
typedef struct fw_map {
    fw_map_slot *slots;
    size_t       cap;
    size_t       count;
    size_t       tombstones;
} fw_map;

void   fw_map_init(fw_map *m);
void   fw_map_free(fw_map *m);
void   fw_map_clear(fw_map *m);
bool   fw_map_set(fw_map *m, const char *key, size_t key_len, void *val);
void  *fw_map_get(const fw_map *m, const char *key, size_t key_len);
bool   fw_map_del(fw_map *m, const char *key, size_t key_len);
void   fw_map_iter(const fw_map *m, void (*cb)(const char *key, size_t key_len, void *val, void *user), void *user);

/* --------------------------------------------------------------- atomics & threads */
#if defined(_MSC_VER) && !defined(__clang__)
typedef volatile int64_t fw_atomic_i64;
typedef volatile int     fw_atomic_int;
#else
#include <stdatomic.h>
typedef _Atomic int64_t  fw_atomic_i64;
typedef _Atomic int      fw_atomic_int;
#endif

int     fw_atomic_load_int(const fw_atomic_int *p);
void    fw_atomic_store_int(fw_atomic_int *p, int v);
int     fw_atomic_exchange_int(fw_atomic_int *p, int v);
int     fw_atomic_fetch_add_int(fw_atomic_int *p, int v);
int64_t fw_atomic_load_i64(const fw_atomic_i64 *p);
void    fw_atomic_store_i64(fw_atomic_i64 *p, int64_t v);
int64_t fw_atomic_fetch_add_i64(fw_atomic_i64 *p, int64_t v);

typedef struct fw_thread { void *impl; } fw_thread;
typedef struct fw_mutex  { void *impl; } fw_mutex;
typedef struct fw_cond   { void *impl; } fw_cond;
typedef int (*fw_thread_fn)(void *arg);

fw_status fw_thread_start(fw_thread *t, fw_thread_fn fn, void *arg);
void      fw_thread_join(fw_thread *t);

fw_status fw_mutex_init(fw_mutex *m);
void      fw_mutex_deinit(fw_mutex *m);
void      fw_mutex_lock(fw_mutex *m);
void      fw_mutex_unlock(fw_mutex *m);

fw_status fw_cond_init(fw_cond *c);
void      fw_cond_deinit(fw_cond *c);
void      fw_cond_wait(fw_cond *c, fw_mutex *m);
void      fw_cond_signal(fw_cond *c);
void      fw_cond_broadcast(fw_cond *c);

void      fw_sleep_ms(uint32_t ms);
uint64_t  fw_monotonic_ms(void);
uint64_t  fw_unix_ms(void);

/* --------------------------------------------------------------- crypto & zlib */
uint64_t fw_fnv1a64(const void *data, size_t len);
uint32_t fw_crc32(const void *data, size_t len);
void     fw_sha1(const void *data, size_t len, uint8_t out[20]);
void     fw_sha256(const void *data, size_t len, uint8_t out[32]);
void     fw_hmac_sha256(const void *key, size_t key_len, const void *data, size_t data_len, uint8_t out[32]);
void     fw_md5(const void *data, size_t len, uint8_t out[16]);

bool     fw_base64_encode(fw_buf *out, const uint8_t *data, size_t len, bool url_safe, bool pad);
bool     fw_base64_decode(fw_buf *out, const char *s, size_t len);
void     fw_hex_encode(fw_buf *out, const uint8_t *data, size_t len, bool upper);
bool     fw_hex_decode(fw_buf *out, const char *s, size_t len);

/* Inflate zlib or raw deflate stream into out (guarded by max_out) */
fw_status fw_zlib_inflate(const uint8_t *in, size_t in_len, bool raw_deflate, size_t max_out, fw_buf *out);

/* --------------------------------------------------------------- http client */
typedef struct fw_http_header {
    const char *name;
    const char *value;
} fw_http_header;

typedef struct fw_http_request {
    const char           *method;       /* NULL or "GET" / "POST" */
    const char           *url;
    const fw_http_header *headers;
    size_t                header_count;
    const void           *body;
    size_t                body_len;
    const char           *user_agent;   /* optional override */
    uint32_t              timeout_ms;   /* 0 -> client default */
    uint32_t              connect_ms;   /* 0 -> client default */
    size_t                max_body;     /* 0 -> client default (e.g. 2 MiB) */
    int                   max_retries;  /* 0 -> no retry; >0 retries 429/5xx */
    const fw_atomic_int  *cancel_flag;  /* optional shared cancellation flag */
} fw_http_request;

typedef struct fw_http_response {
    fw_status status;
    int       http_code;
    uint32_t  retry_after_ms;
    char     *content_type;
    fw_buf    body;
    char      error[256];
} fw_http_response;

/* Streaming sink: return false to abort */
typedef bool (*fw_http_chunk_fn)(const void *chunk, size_t len, void *user);

typedef struct fw_http_client fw_http_client;

typedef fw_status (*fw_http_transport_fn)(
    void *transport_user,
    const fw_http_request *req,
    fw_http_response *resp,
    fw_http_chunk_fn stream_cb,
    void *stream_user
);

typedef struct fw_http_config {
    uint32_t             default_timeout_ms;
    uint32_t             default_connect_ms;
    size_t               default_max_body;
    const char          *default_user_agent;
    fw_http_transport_fn custom_transport; /* NULL -> built-in libcurl */
    void                *transport_user;
} fw_http_config;

fw_http_client *fw_http_create(const fw_http_config *cfg);
void            fw_http_destroy(fw_http_client *c);
fw_status       fw_http_exec(fw_http_client *c, const fw_http_request *req, fw_http_response *resp);
fw_status       fw_http_stream(fw_http_client *c, const fw_http_request *req, fw_http_chunk_fn cb, void *user, fw_http_response *meta_resp);
void            fw_http_response_free(fw_http_response *r);

/* --------------------------------------------------------------- logging */
typedef enum fw_log_level {
    FW_LOG_ERROR = 0,
    FW_LOG_WARN  = 1,
    FW_LOG_INFO  = 2,
    FW_LOG_DEBUG = 3
} fw_log_level;

void fw_log_set_level(fw_log_level lvl);
void fw_log(fw_log_level lvl, const char *tag, const char *fmt, ...);

#ifdef __cplusplus
}
#endif

#endif /* VEY_FW_H */
