#include "vey_fw_fs.h"

#include "vey_fw_fs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#  include <direct.h>
#  include <sys/stat.h>
#  define path_mkdir(p) _mkdir(p)
#  define PATH_SEP '\\'
#else
#  include <sys/stat.h>
#  include <sys/types.h>
#  define path_mkdir(p) mkdir(p, 0755)
#  define PATH_SEP '/'
#endif

bool fw_fs_read_file(const char *path, fw_buf *out) {
    if (!path || !out) return false;
    fw_buf_init(out);
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return false;
    }
    long size = ftell(f);
    if (size < 0) {
        fclose(f);
        return false;
    }
    rewind(f);
    if (!fw_buf_reserve(out, (size_t)size)) {
        fclose(f);
        return false;
    }
    if (size > 0) {
        size_t got = fread(out->data, 1, (size_t)size, f);
        if (got != (size_t)size) {
            fclose(f);
            fw_buf_free(out);
            return false;
        }
        out->len = got;
    }
    if (out->data) out->data[out->len] = '\0';
    fclose(f);
    return true;
}

bool fw_fs_write_file(const char *path, const void *data, size_t len) {
    if (!path) return false;
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    bool ok = true;
    if (len > 0 && data) {
        ok = fwrite(data, 1, len, f) == len;
    }
    if (fclose(f) != 0) ok = false;
    return ok;
}

bool fw_fs_exists(const char *path) {
    if (!path) return false;
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

bool fw_fs_mkdir_p(const char *path) {
    if (!path || !path[0]) return false;
    size_t len = strlen(path);
    char *tmp = (char *)malloc(len + 1);
    if (!tmp) return false;
    memcpy(tmp, path, len + 1);
    for (size_t i = 1; i < len; i++) {
        char c = tmp[i];
        if (c == '/' || c == '\\') {
            tmp[i] = '\0';
            /* Skip drive roots like "C:" */
            if (!(i == 2 && tmp[1] == ':')) {
                path_mkdir(tmp);
            }
            tmp[i] = c;
        }
    }
    path_mkdir(tmp);
    free(tmp);
    return true;
}

char *fw_fs_join_path(const char *a, const char *b) {
    if (!a || !a[0]) return fw_strdup(b ? b : "");
    if (!b || !b[0]) return fw_strdup(a);
    fw_buf out;
    fw_buf_init(&out);
    fw_buf_puts(&out, a);
    char last = a[strlen(a) - 1];
    if (last != '/' && last != '\\') fw_buf_putc(&out, PATH_SEP);
    fw_buf_puts(&out, b);
    return fw_buf_take(&out, NULL);
}
