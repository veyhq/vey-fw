#include "vey_fw_js.h"

#if defined(VEY_FW_WITH_JS)
#include "quickjs.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

struct fw_js_vm {
    JSRuntime *rt;
    JSContext *ctx;
    uint32_t   timeout_ms;
    uint64_t   deadline_ms;
    bool       timed_out;
};

static int js_interrupt_cb(JSRuntime *rt, void *opaque) {
    (void)rt;
    fw_js_vm *vm = (fw_js_vm *)opaque;
    if (vm->deadline_ms > 0 && fw_monotonic_ms() >= vm->deadline_ms) {
        vm->timed_out = true;
        return 1;
    }
    return 0;
}

fw_js_vm *fw_js_create(const fw_js_config *cfg) {
    fw_js_vm *vm = (fw_js_vm *)calloc(1, sizeof(*vm));
    if (!vm) return NULL;
    size_t mem = (cfg && cfg->memory_limit_bytes) ? cfg->memory_limit_bytes : (128u * 1024u * 1024u);
    size_t stk = (cfg && cfg->stack_size_bytes)   ? cfg->stack_size_bytes   : (512u * 1024u);
    vm->timeout_ms = (cfg && cfg->timeout_ms)     ? cfg->timeout_ms         : 15000u;

    vm->rt = JS_NewRuntime();
    if (!vm->rt) { free(vm); return NULL; }
    JS_SetMemoryLimit(vm->rt, mem);
    JS_SetMaxStackSize(vm->rt, stk);
    JS_SetInterruptHandler(vm->rt, js_interrupt_cb, vm);

    vm->ctx = JS_NewContext(vm->rt);
    if (!vm->ctx) {
        JS_FreeRuntime(vm->rt);
        free(vm);
        return NULL;
    }
    return vm;
}

void fw_js_destroy(fw_js_vm *vm) {
    if (!vm) return;
    if (vm->ctx) JS_FreeContext(vm->ctx);
    if (vm->rt) JS_FreeRuntime(vm->rt);
    free(vm);
}

fw_status fw_js_eval(fw_js_vm *vm, const char *code, size_t len, const char *filename,
                     char **out_json, char *err_buf, size_t err_cap) {
    if (!vm || !code) return FW_ERR_INVALID;
    if (out_json) *out_json = NULL;
    if (err_buf && err_cap > 0) err_buf[0] = '\0';

    vm->timed_out = false;
    vm->deadline_ms = vm->timeout_ms ? (fw_monotonic_ms() + vm->timeout_ms) : 0;
    JS_UpdateStackTop(vm->rt);

    JSValue val = JS_Eval(vm->ctx, code, len, filename ? filename : "<eval>", JS_EVAL_TYPE_GLOBAL);
    vm->deadline_ms = 0;

    if (JS_IsException(val)) {
        JSValue ex = JS_GetException(vm->ctx);
        const char *msg = JS_ToCString(vm->ctx, ex);
        if (err_buf && err_cap > 0) {
            snprintf(err_buf, err_cap, "%s", msg ? msg : "js exception");
        }
        if (msg) JS_FreeCString(vm->ctx, msg);
        JS_FreeValue(vm->ctx, ex);
        return vm->timed_out ? FW_ERR_TIMEOUT : FW_ERR_PARSE;
    }

    if (out_json) {
        JSValue json_val = JS_JSONStringify(vm->ctx, val, JS_UNDEFINED, JS_UNDEFINED);
        if (JS_IsException(json_val)) {
            JSValue ex = JS_GetException(vm->ctx);
            const char *msg = JS_ToCString(vm->ctx, ex);
            if (err_buf && err_cap > 0) {
                snprintf(err_buf, err_cap, "%s", msg ? msg : "json stringify failed");
            }
            if (msg) JS_FreeCString(vm->ctx, msg);
            JS_FreeValue(vm->ctx, ex);
            JS_FreeValue(vm->ctx, val);
            return FW_ERR_PARSE;
        }
        const char *jstr = JS_ToCString(vm->ctx, json_val);
        if (jstr) {
            *out_json = fw_strdup(jstr);
            JS_FreeCString(vm->ctx, jstr);
        } else {
            *out_json = fw_strdup("null");
        }
        JS_FreeValue(vm->ctx, json_val);
        if (!*out_json) {
            JS_FreeValue(vm->ctx, val);
            return FW_ERR_OOM;
        }
    }

    JS_FreeValue(vm->ctx, val);
    return FW_OK;
}
#else
fw_js_vm *fw_js_create(const fw_js_config *cfg) { (void)cfg; return NULL; }
void      fw_js_destroy(fw_js_vm *vm) { (void)vm; }
fw_status fw_js_eval(fw_js_vm *vm, const char *code, size_t len, const char *filename,
                     char **out_json, char *err_buf, size_t err_cap) {
    (void)vm; (void)code; (void)len; (void)filename; (void)out_json; (void)err_buf; (void)err_cap;
    return FW_ERR_UNSUPPORTED;
}
#endif
