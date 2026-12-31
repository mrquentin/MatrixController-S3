/* Matrix Controller's platform layer for WAMR, for the board and for the browser simulator.
 *
 * Everything that uses the runtime does so under one lock (AppManager's), from an ordinary task: so
 * there are no threads or locks here, and nothing of the operating system is offered to apps. */
#ifndef _PLATFORM_INTERNAL_H
#define _PLATFORM_INTERNAL_H

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#ifdef __EMSCRIPTEN__
/* Emscripten has the WASI types that platform_wasi_types.h would define again */
#include <wasi/api.h>
#define _PLATFORM_WASI_TYPES_H
#endif

/* What the runtime can do. This is read before core/config.h, which has the defaults. sdk/build.py
 * compiles the apps for it. BUILD_TARGET only matters for calls into C, and those here are all "raw"
 * ones that need no conversion: this one is right for a 32-bit CPU without unaligned access */
#define BUILD_TARGET_XTENSA
#define BUILD_TARGET "XTENSA"
#define WASM_ENABLE_INTERP 1
#define WASM_ENABLE_FAST_INTERP 1
#define WASM_ENABLE_INSTRUCTION_METERING 1
#define WASM_ENABLE_BULK_MEMORY 1
#define WASM_ENABLE_SHRUNK_MEMORY 0
#define WASM_ENABLE_LOG 0
#define WASM_DISABLE_HW_BOUND_CHECK 1
#define WASM_DISABLE_STACK_HW_BOUND_CHECK 1
#define BH_MALLOC wasm_runtime_malloc
#define BH_FREE wasm_runtime_free

#ifdef __cplusplus
extern "C" {
#endif

typedef int korp_tid;
typedef int korp_mutex;
typedef int korp_cond;
typedef int korp_thread;
typedef int korp_rwlock;
typedef int korp_sem;
#define OS_THREAD_MUTEX_INITIALIZER 0

#define BH_APPLET_PRESERVED_STACK_SIZE (2 * BH_KB)
#define BH_THREAD_DEFAULT_PRIORITY 1

typedef int os_file_handle;
typedef void *os_dir_stream;
typedef int os_raw_file_handle;
typedef struct { int unused; } os_poll_file_handle;
typedef unsigned int os_nfds_t;
typedef struct timespec os_timespec;

static inline int os_getpagesize(void) { return 4096; }
static inline os_file_handle os_get_invalid_handle(void) { return -1; }

#ifdef __cplusplus
}
#endif

#endif
