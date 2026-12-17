#ifndef VEY_FW_SERVER_H
#define VEY_FW_SERVER_H

#include "vey_fw.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct fw_http_srv_req fw_http_srv_req;

struct fw_http_srv_req {
    char   *method;       /* "GET", "POST", "OPTIONS", etc. */
    char   *path;         /* "/api/lyrics" */
    char   *query;        /* "name=foo&artist=bar" or NULL */
    char   *body;         /* pointer into request buffer */
    size_t  body_len;

    /* Internal header key/value storage */
    char  **header_keys;
    char  **header_vals;
    size_t  header_count;
};

const char *fw_http_srv_req_header(const fw_http_srv_req *req, const char *name);
char       *fw_http_srv_req_query_param(const fw_http_srv_req *req, const char *name); /* caller frees */

typedef struct fw_http_srv_resp {
    int         status_code;
    const char *content_type; /* defaults to "application/json" */
    fw_buf      body;
    fw_buf      extra_headers;
} fw_http_srv_resp;

void fw_http_srv_resp_init(fw_http_srv_resp *resp);
void fw_http_srv_resp_free(fw_http_srv_resp *resp);
void fw_http_srv_resp_set_json(fw_http_srv_resp *resp, int status, const char *json_str);
void fw_http_srv_resp_set_error(fw_http_srv_resp *resp, int status, const char *error_msg);
void fw_http_srv_resp_add_header(fw_http_srv_resp *resp, const char *key, const char *val);

/* Serve a local file from disk with optional Range request header support (200/206). */
bool fw_http_srv_resp_serve_file(fw_http_srv_resp *resp, const char *file_path,
                                 const fw_http_srv_req *req);

typedef void (*fw_http_handler_fn)(const fw_http_srv_req *req, fw_http_srv_resp *resp, void *user);

typedef struct fw_http_server fw_http_server;

/* Create an HTTP server listening on host (e.g. "127.0.0.1") and port (0 for auto). */
fw_http_server *fw_http_server_create(const char *host, uint16_t port,
                                      fw_http_handler_fn handler, void *user);

/* Start background accept loop thread. */
fw_status       fw_http_server_start(fw_http_server *srv);

/* Stop server (closes listening socket, waits for background thread). */
void            fw_http_server_stop(fw_http_server *srv);

/* Destroy server and release resources. */
void            fw_http_server_destroy(fw_http_server *srv);

/* Bound port (useful when port 0 was passed to pick any free OS port). */
uint16_t        fw_http_server_port(const fw_http_server *srv);

#ifdef __cplusplus
}
#endif

#endif /* VEY_FW_SERVER_H */
