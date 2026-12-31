#include "platform_api_vmcore.h"
#include "platform_api_extension.h"

#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

/* Only PSRAM: internal memory is short, and WiFi, TLS and the panel need it */
#define CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
/* The heap aligns to 4 bytes, WAMR needs 8 */
void *os_malloc(unsigned size) { return heap_caps_aligned_alloc(8, size, CAPS); }
void *os_realloc(void *ptr, unsigned size)
{
    void *moved = os_malloc(size);
    if (!moved)
        return NULL;
    if (ptr) {
        size_t old_size = heap_caps_get_allocated_size(ptr);
        memcpy(moved, ptr, old_size < size ? old_size : size);
        os_free(ptr);
    }
    return moved;
}
void os_free(void *ptr) { heap_caps_free(ptr); }

uint64 os_time_get_boot_us(void) { return (uint64)esp_timer_get_time(); }
/* The runtime stops an app before it overflows the stack of the task that runs it */
uint8 *os_thread_get_stack_boundary(void) { return (uint8 *)pxTaskGetStackStart(NULL); }
#else
void *os_malloc(unsigned size) { return malloc(size); }
void *os_realloc(void *ptr, unsigned size) { return realloc(ptr, size); }
void os_free(void *ptr) { free(ptr); }
uint64 os_time_get_boot_us(void) { return 0; }
uint8 *os_thread_get_stack_boundary(void) { return NULL; }
#endif

uint64 os_time_thread_cputime_us(void) { return os_time_get_boot_us(); }

int bh_platform_init(void) { return 0; }
void bh_platform_destroy(void) {}
int os_printf(const char *format, ...) { (void)format; return 0; }
int os_vprintf(const char *format, va_list ap) { (void)format; (void)ap; return 0; }

korp_tid os_self_thread(void) { return 1; }
void os_thread_jit_write_protect_np(bool enabled) { (void)enabled; }
int os_mutex_init(korp_mutex *mutex) { *mutex = 0; return BHT_OK; }
int os_mutex_destroy(korp_mutex *mutex) { (void)mutex; return BHT_OK; }
int os_mutex_lock(korp_mutex *mutex) { (void)mutex; return BHT_OK; }
int os_mutex_unlock(korp_mutex *mutex) { (void)mutex; return BHT_OK; }
int os_cond_init(korp_cond *cond) { (void)cond; return BHT_OK; }
int os_cond_destroy(korp_cond *cond) { (void)cond; return BHT_OK; }

/* An app's memory. Nothing here is ever executable */
void *os_mmap(void *hint, size_t size, int prot, int flags, os_file_handle file)
{
    void *memory;
    (void)hint;
    (void)prot;
    (void)flags;
    (void)file;
    memory = os_malloc(size);
    if (memory)
        memset(memory, 0, size);
    return memory;
}
void os_munmap(void *addr, size_t size)
{
    (void)size;
    os_free(addr);
}
int os_mprotect(void *addr, size_t size, int prot)
{
    (void)addr;
    (void)size;
    (void)prot;
    return 0;
}
void *os_mremap(void *old_addr, size_t old_size, size_t new_size) { return os_mremap_slow(old_addr, old_size, new_size); }
void os_dcache_flush(void) {}
void os_icache_flush(void *start, size_t len) { (void)start; (void)len; }

/* Part of the C API for embedding WAMR, which is left out: nothing here makes traps that way */
void wasm_trap_delete(void *trap) { (void)trap; }
