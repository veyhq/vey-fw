# vey-fw

Shared C11 framework underneath every Vey native library and service.

## Layers

| Area | Header | Contents |
| --- | --- | --- |
| Memory | `vey_fw.h` | Arena allocator, `fw_buf` growable buffer, UTF-8 codec |
| Strings | `vey_fw.h` | `fw_strdup`, case-insensitive compare/search, trim, URL encode/decode, XML escape, HTML decode |
| Map | `vey_fw.h` | Open-addressed string-keyed hash map (FNV-1a 64) |
| Threads | `vey_fw.h` | Mutexes, condvars, threads, atomics, monotonic clock |
| Crypto | `vey_fw.h` | FNV-1a, CRC-32, SHA-1, SHA-256, HMAC-SHA256, MD5, base64, hex, zlib inflate |
| JSON | `vey_fw_json.h` | yyjson read helpers and mutable builders |
| HTTP client | `vey_fw.h` | libcurl-backed client with retry, streaming sink, cancellation |
| HTTP server | `vey_fw_server.h` | Lightweight embedded HTTP/1.1 server, static files with Range support |
| JS engine | `vey_fw_js.h` | QuickJS-ng VM wrapper |
| Filesystem | `vey_fw_fs.h` | Whole-file read/write, dirs, path join |
| Logging | `vey_fw.h` | Leveled `fw_log` |

## Build

Built as part of the Vey C workspace (the root CMake project also provides yyjson, zlib, libcurl and QuickJS-ng):

```sh
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release
```
