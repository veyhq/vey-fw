#include "vey_fw_json.h"
#include <string.h>

const char *fw_json_str(yyjson_val *obj, const char *key) {
    if (!obj || !key || !yyjson_is_obj(obj)) return NULL;
    yyjson_val *v = yyjson_obj_get(obj, key);
    return yyjson_get_str(v);
}

bool fw_json_i64(yyjson_val *obj, const char *key, int64_t *out) {
    if (!obj || !key || !out || !yyjson_is_obj(obj)) return false;
    yyjson_val *v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_int(v)) return false;
    *out = yyjson_get_sint(v);
    return true;
}

bool fw_json_u64(yyjson_val *obj, const char *key, uint64_t *out) {
    if (!obj || !key || !out || !yyjson_is_obj(obj)) return false;
    yyjson_val *v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_uint(v)) return false;
    *out = yyjson_get_uint(v);
    return true;
}

bool fw_json_f64(yyjson_val *obj, const char *key, double *out) {
    if (!obj || !key || !out || !yyjson_is_obj(obj)) return false;
    yyjson_val *v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_num(v)) return false;
    *out = yyjson_get_num(v);
    return true;
}

bool fw_json_bool(yyjson_val *obj, const char *key, bool *out) {
    if (!obj || !key || !out || !yyjson_is_obj(obj)) return false;
    yyjson_val *v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_bool(v)) return false;
    *out = yyjson_get_bool(v);
    return true;
}

yyjson_val *fw_json_ptr(yyjson_val *root, const char *pointer) {
    if (!root || !pointer) return NULL;
    return yyjson_ptr_get(root, pointer);
}

bool fw_json_mut_add_opt_str(yyjson_mut_doc *doc, yyjson_mut_val *obj, const char *key, const char *val) {
    if (!doc || !obj || !key) return false;
    if (!val || !val[0]) return true;
    return yyjson_mut_obj_add_str(doc, obj, key, val);
}

bool fw_json_mut_add_opt_u64(yyjson_mut_doc *doc, yyjson_mut_val *obj, const char *key, bool has, uint64_t val) {
    if (!doc || !obj || !key) return false;
    if (!has) return true;
    return yyjson_mut_obj_add_uint(doc, obj, key, val);
}
