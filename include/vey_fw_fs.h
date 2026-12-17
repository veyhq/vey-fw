#ifndef VEY_FW_FS_H
#define VEY_FW_FS_H

#include "vey_fw.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Small portable filesystem helpers shared by the services. */

/* Read a whole file into out (initialized here). False on open/read error. */
bool fw_fs_read_file(const char *path, fw_buf *out);

/* Write (create/truncate) a whole file. False on error. */
bool fw_fs_write_file(const char *path, const void *data, size_t len);

/* True when the path names an existing regular file. */
bool fw_fs_exists(const char *path);

/* Create every missing directory in path. True when it exists afterwards. */
bool fw_fs_mkdir_p(const char *path);

/* Join two path fragments with the platform separator. Caller frees. */
char *fw_fs_join_path(const char *a, const char *b);

#ifdef __cplusplus
}
#endif

#endif /* VEY_FW_FS_H */
