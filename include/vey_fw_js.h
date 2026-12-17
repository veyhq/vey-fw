#ifndef VEY_FW_JS_H
#define VEY_FW_JS_H

#include "vey_fw.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct fw_js_vm fw_js_vm;

typedef struct fw_js_config {
    size_t   memory_limit_bytes; /* 0 -> 128 MiB */
    size_t   stack_size_bytes;   /* 0 -> 2 MiB */
    uint32_t timeout_ms;         /* 0 -> 15000 ms */
} fw_js_config;

fw_js_vm *fw_js_create(const fw_js_config *cfg);
void      fw_js_destroy(fw_js_vm *vm);

/* Evaluate code; if out_json is non-NULL, serialize return value as JSON (caller frees). */
fw_status fw_js_eval(fw_js_vm *vm, const char *code, size_t len, const char *filename,
                     char **out_json, char *err_buf, size_t err_cap);

#ifdef __cplusplus
}
#endif

#endif /* VEY_FW_JS_H */
