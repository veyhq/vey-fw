#ifndef VEY_FW_JSON_H
#define VEY_FW_JSON_H

#include "vey_fw.h"
#include "yyjson.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Safe read helpers over yyjson_val* */
const char *fw_json_str(yyjson_val *obj, const char *key);
bool        fw_json_i64(yyjson_val *obj, const char *key, int64_t *out);
bool        fw_json_u64(yyjson_val *obj, const char *key, uint64_t *out);
bool        fw_json_f64(yyjson_val *obj, const char *key, double *out);
bool        fw_json_bool(yyjson_val *obj, const char *key, bool *out);

/* Pointer lookup ("/a/b/0/c") returning NULL if missing */
yyjson_val *fw_json_ptr(yyjson_val *root, const char *pointer);

/* Mutable helpers returning false cleanly on allocation errors */
bool fw_json_mut_add_opt_str(yyjson_mut_doc *doc, yyjson_mut_val *obj, const char *key, const char *val);
bool fw_json_mut_add_opt_u64(yyjson_mut_doc *doc, yyjson_mut_val *obj, const char *key, bool has, uint64_t val);

#ifdef __cplusplus
}
#endif

#endif /* VEY_FW_JSON_H */
