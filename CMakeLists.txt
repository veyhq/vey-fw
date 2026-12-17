function(vey_apply_c_flags tgt)
  set_target_properties(${tgt} PROPERTIES POSITION_INDEPENDENT_CODE ON C_STANDARD 11)
  if(MSVC)
    target_compile_options(${tgt} PRIVATE /O2 /std:c11 /Zc:__STDC__ /W4 /WX /permissive- /wd4127)
  else()
    target_compile_options(${tgt} PRIVATE -O3 -std=c11 -Wall -Wextra -Werror -Wpedantic)
    target_compile_definitions(${tgt} PRIVATE _DEFAULT_SOURCE _POSIX_C_SOURCE=200809L)
  endif()
endfunction()

# 1. Pure core (mem, map, crypto, json, log, thread_atomics/threads, optional zlib)
add_library(vey_fw_core STATIC
  src/mem.c
  src/map.c
  src/thread.c
  src/crypto.c
  src/json.c
  src/log.c
  src/fs.c
)
add_library(vey::fw_core ALIAS vey_fw_core)
target_include_directories(vey_fw_core PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_link_libraries(vey_fw_core PUBLIC yyjson)
if(VEY_C_WITH_ZLIB OR VEY_C_WITH_HTTP)
  target_compile_definitions(vey_fw_core PUBLIC VEY_FW_WITH_ZLIB=1)
  target_link_libraries(vey_fw_core PUBLIC ZLIB::ZLIB)
endif()
vey_apply_c_flags(vey_fw_core)

# 2. Networking layer (libcurl client + lightweight embedded HTTP server)
add_library(vey_fw_net STATIC src/http.c src/server.c)
add_library(vey::fw_net ALIAS vey_fw_net)
target_link_libraries(vey_fw_net PUBLIC vey_fw_core)
if(WIN32)
  target_link_libraries(vey_fw_net PUBLIC ws2_32)
endif()
if(VEY_C_WITH_HTTP)
  target_compile_definitions(vey_fw_net PUBLIC VEY_FW_WITH_HTTP=1)
  target_link_libraries(vey_fw_net PUBLIC CURL::libcurl_static)
endif()
vey_apply_c_flags(vey_fw_net)

# 3. Embedded JS engine (QuickJS-ng)
add_library(vey_fw_js STATIC src/js.c)
add_library(vey::fw_js ALIAS vey_fw_js)
target_link_libraries(vey_fw_js PUBLIC vey_fw_core)
if(VEY_C_WITH_JS)
  target_compile_definitions(vey_fw_js PUBLIC VEY_FW_WITH_JS=1)
  target_link_libraries(vey_fw_js PRIVATE qjs)
endif()
vey_apply_c_flags(vey_fw_js)

# Umbrella target linking all enabled framework layers
add_library(vey_fw INTERFACE)
add_library(vey::fw ALIAS vey_fw)
target_link_libraries(vey_fw INTERFACE vey_fw_core vey_fw_net vey_fw_js)

if(VEY_C_TESTS)
  add_executable(test_vey_fw tests/test_fw.c)
  target_link_libraries(test_vey_fw PRIVATE vey_fw)
  add_test(NAME test_vey_fw COMMAND test_vey_fw)
endif()
