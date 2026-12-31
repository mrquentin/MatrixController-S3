// What the C library expects from an operating system. The controller has none for apps, so it's answered
// here, inside the app, rather than by imports that the controller would have to offer.

#include <cstddef>
#include <cstdint>
#include <wasi/api.h>
#include "Host.h"

extern "C" {
    // Emscripten calls this whenever the app's memory grows, for JavaScript. Nobody has to know here
    void emscripten_notify_memory_growth(size_t) {}

    // No environment variables. Asked for by strftime(), which looks for a time zone
    __wasi_errno_t __wasi_environ_sizes_get(__wasi_size_t* count, __wasi_size_t* size) {
        *count = 0;
        *size = 0;
        return __WASI_ERRNO_SUCCESS;
    }
    __wasi_errno_t __wasi_environ_get(uint8_t**, uint8_t*) { return __WASI_ERRNO_SUCCESS; }

    // printf() goes to the controller's log
    __wasi_errno_t __wasi_fd_write(__wasi_fd_t, const __wasi_ciovec_t* parts, const size_t count, __wasi_size_t* written) {
        *written = 0;
        for (size_t i = 0; i < count; ++i) {
            hostLog(reinterpret_cast<const char*>(parts[i].buf), parts[i].buf_len);
            *written += parts[i].buf_len;
        }
        return __WASI_ERRNO_SUCCESS;
    }
    __wasi_errno_t __wasi_fd_close(__wasi_fd_t) { return __WASI_ERRNO_BADF; }
    __wasi_errno_t __wasi_fd_seek(__wasi_fd_t, __wasi_filedelta_t, __wasi_whence_t, __wasi_filesize_t*) {
        return __WASI_ERRNO_SPIPE;
    }

    // exit() and abort(): the controller sees the app stop
    void __wasi_proc_exit(__wasi_exitcode_t) { __builtin_trap(); }
}
