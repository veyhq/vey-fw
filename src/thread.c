#include "vey_fw.h"
#include <stdlib.h>
#include <time.h>

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#  include <process.h>
#  include <intrin.h>

int fw_atomic_load_int(const fw_atomic_int *p) {
    return (int)*p;
}
void fw_atomic_store_int(fw_atomic_int *p, int v) {
    *p = (volatile int)v;
    _ReadWriteBarrier();
}
int fw_atomic_exchange_int(fw_atomic_int *p, int v) {
    return (int)_InterlockedExchange((volatile LONG *)p, (LONG)v);
}
int fw_atomic_fetch_add_int(fw_atomic_int *p, int v) {
    return (int)_InterlockedExchangeAdd((volatile LONG *)p, (LONG)v);
}
int64_t fw_atomic_load_i64(const fw_atomic_i64 *p) {
    return (int64_t)*p;
}
void fw_atomic_store_i64(fw_atomic_i64 *p, int64_t v) {
    *p = (volatile int64_t)v;
    _ReadWriteBarrier();
}
int64_t fw_atomic_fetch_add_i64(fw_atomic_i64 *p, int64_t v) {
    return (int64_t)_InterlockedExchangeAdd64((volatile LONG64 *)p, (LONG64)v);
}

typedef struct win_thread_ctx {
    fw_thread_fn fn;
    void *arg;
} win_thread_ctx;

static unsigned __stdcall win_thread_entry(void *arg) {
    win_thread_ctx *ctx = (win_thread_ctx *)arg;
    fw_thread_fn fn = ctx->fn;
    void *u = ctx->arg;
    free(ctx);
    return (unsigned)fn(u);
}

fw_status fw_thread_start(fw_thread *t, fw_thread_fn fn, void *arg) {
    if (!t || !fn) return FW_ERR_INVALID;
    win_thread_ctx *ctx = (win_thread_ctx *)malloc(sizeof(*ctx));
    if (!ctx) return FW_ERR_OOM;
    ctx->fn = fn;
    ctx->arg = arg;
    uintptr_t h = _beginthreadex(NULL, 0, win_thread_entry, ctx, 0, NULL);
    if (!h) {
        free(ctx);
        return FW_ERR_OOM;
    }
    t->impl = (void *)h;
    return FW_OK;
}

void fw_thread_join(fw_thread *t) {
    if (!t || !t->impl) return;
    WaitForSingleObject((HANDLE)t->impl, INFINITE);
    CloseHandle((HANDLE)t->impl);
    t->impl = NULL;
}

fw_status fw_mutex_init(fw_mutex *m) {
    if (!m) return FW_ERR_INVALID;
    CRITICAL_SECTION *cs = (CRITICAL_SECTION *)malloc(sizeof(*cs));
    if (!cs) return FW_ERR_OOM;
    InitializeCriticalSection(cs);
    m->impl = cs;
    return FW_OK;
}

void fw_mutex_deinit(fw_mutex *m) {
    if (!m || !m->impl) return;
    DeleteCriticalSection((CRITICAL_SECTION *)m->impl);
    free(m->impl);
    m->impl = NULL;
}

void fw_mutex_lock(fw_mutex *m) {
    if (m && m->impl) EnterCriticalSection((CRITICAL_SECTION *)m->impl);
}

void fw_mutex_unlock(fw_mutex *m) {
    if (m && m->impl) LeaveCriticalSection((CRITICAL_SECTION *)m->impl);
}

fw_status fw_cond_init(fw_cond *c) {
    if (!c) return FW_ERR_INVALID;
    CONDITION_VARIABLE *cv = (CONDITION_VARIABLE *)malloc(sizeof(*cv));
    if (!cv) return FW_ERR_OOM;
    InitializeConditionVariable(cv);
    c->impl = cv;
    return FW_OK;
}

void fw_cond_deinit(fw_cond *c) {
    if (!c) return;
    free(c->impl);
    c->impl = NULL;
}

void fw_cond_wait(fw_cond *c, fw_mutex *m) {
    if (c && c->impl && m && m->impl) {
        SleepConditionVariableCS((CONDITION_VARIABLE *)c->impl, (CRITICAL_SECTION *)m->impl, INFINITE);
    }
}

void fw_cond_signal(fw_cond *c) {
    if (c && c->impl) WakeConditionVariable((CONDITION_VARIABLE *)c->impl);
}

void fw_cond_broadcast(fw_cond *c) {
    if (c && c->impl) WakeAllConditionVariable((CONDITION_VARIABLE *)c->impl);
}

void fw_sleep_ms(uint32_t ms) { Sleep(ms); }

uint64_t fw_monotonic_ms(void) {
    return (uint64_t)GetTickCount64();
}

uint64_t fw_unix_ms(void) {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    uint64_t t = ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
    /* Windows epoch 1601-01-01 -> Unix 1970-01-01 = 11644473600 seconds */
    return (t / 10000ULL) - 11644473600000ULL;
}

#elif defined(__EMSCRIPTEN__)

int fw_atomic_load_int(const fw_atomic_int *p) { return atomic_load_explicit(p, memory_order_acquire); }
void fw_atomic_store_int(fw_atomic_int *p, int v) { atomic_store_explicit(p, v, memory_order_release); }
int fw_atomic_exchange_int(fw_atomic_int *p, int v) { return atomic_exchange_explicit(p, v, memory_order_acq_rel); }
int fw_atomic_fetch_add_int(fw_atomic_int *p, int v) { return atomic_fetch_add_explicit(p, v, memory_order_acq_rel); }
int64_t fw_atomic_load_i64(const fw_atomic_i64 *p) { return atomic_load_explicit(p, memory_order_acquire); }
void fw_atomic_store_i64(fw_atomic_i64 *p, int64_t v) { atomic_store_explicit(p, v, memory_order_release); }
int64_t fw_atomic_fetch_add_i64(fw_atomic_i64 *p, int64_t v) { return atomic_fetch_add_explicit(p, v, memory_order_acq_rel); }

fw_status fw_thread_start(fw_thread *t, fw_thread_fn fn, void *arg) { (void)t; (void)fn; (void)arg; return FW_ERR_UNSUPPORTED; }
void fw_thread_join(fw_thread *t) { (void)t; }
fw_status fw_mutex_init(fw_mutex *m) { (void)m; return FW_OK; }
void fw_mutex_deinit(fw_mutex *m) { (void)m; }
void fw_mutex_lock(fw_mutex *m) { (void)m; }
void fw_mutex_unlock(fw_mutex *m) { (void)m; }
fw_status fw_cond_init(fw_cond *c) { (void)c; return FW_OK; }
void fw_cond_deinit(fw_cond *c) { (void)c; }
void fw_cond_wait(fw_cond *c, fw_mutex *m) { (void)c; (void)m; }
void fw_cond_signal(fw_cond *c) { (void)c; }
void fw_cond_broadcast(fw_cond *c) { (void)c; }
void fw_sleep_ms(uint32_t ms) { (void)ms; }
uint64_t fw_monotonic_ms(void) { return (uint64_t)((double)clock() * 1000.0 / CLOCKS_PER_SEC); }
uint64_t fw_unix_ms(void) { return (uint64_t)time(NULL) * 1000ULL; }

#else /* POSIX pthread */
#  include <pthread.h>
#  include <unistd.h>

int fw_atomic_load_int(const fw_atomic_int *p) { return atomic_load_explicit(p, memory_order_acquire); }
void fw_atomic_store_int(fw_atomic_int *p, int v) { atomic_store_explicit(p, v, memory_order_release); }
int fw_atomic_exchange_int(fw_atomic_int *p, int v) { return atomic_exchange_explicit(p, v, memory_order_acq_rel); }
int fw_atomic_fetch_add_int(fw_atomic_int *p, int v) { return atomic_fetch_add_explicit(p, v, memory_order_acq_rel); }
int64_t fw_atomic_load_i64(const fw_atomic_i64 *p) { return atomic_load_explicit(p, memory_order_acquire); }
void fw_atomic_store_i64(fw_atomic_i64 *p, int64_t v) { atomic_store_explicit(p, v, memory_order_release); }
int64_t fw_atomic_fetch_add_i64(fw_atomic_i64 *p, int64_t v) { return atomic_fetch_add_explicit(p, v, memory_order_acq_rel); }

typedef struct posix_thread_ctx {
    pthread_t th;
    fw_thread_fn fn;
    void *arg;
} posix_thread_ctx;

static void *posix_thread_entry(void *arg) {
    posix_thread_ctx *ctx = (posix_thread_ctx *)arg;
    fw_thread_fn fn = ctx->fn;
    void *u = ctx->arg;
    /* freed by join */
    (void)fn(u);
    return NULL;
}

fw_status fw_thread_start(fw_thread *t, fw_thread_fn fn, void *arg) {
    if (!t || !fn) return FW_ERR_INVALID;
    posix_thread_ctx *ctx = (posix_thread_ctx *)malloc(sizeof(*ctx));
    if (!ctx) return FW_ERR_OOM;
    ctx->fn = fn;
    ctx->arg = arg;
    if (pthread_create(&ctx->th, NULL, posix_thread_entry, ctx) != 0) {
        free(ctx);
        return FW_ERR_OOM;
    }
    t->impl = ctx;
    return FW_OK;
}

void fw_thread_join(fw_thread *t) {
    if (!t || !t->impl) return;
    posix_thread_ctx *ctx = (posix_thread_ctx *)t->impl;
    pthread_join(ctx->th, NULL);
    free(ctx);
    t->impl = NULL;
}

fw_status fw_mutex_init(fw_mutex *m) {
    if (!m) return FW_ERR_INVALID;
    pthread_mutex_t *pm = (pthread_mutex_t *)malloc(sizeof(*pm));
    if (!pm) return FW_ERR_OOM;
    pthread_mutex_init(pm, NULL);
    m->impl = pm;
    return FW_OK;
}

void fw_mutex_deinit(fw_mutex *m) {
    if (!m || !m->impl) return;
    pthread_mutex_destroy((pthread_mutex_t *)m->impl);
    free(m->impl);
    m->impl = NULL;
}

void fw_mutex_lock(fw_mutex *m) {
    if (m && m->impl) pthread_mutex_lock((pthread_mutex_t *)m->impl);
}

void fw_mutex_unlock(fw_mutex *m) {
    if (m && m->impl) pthread_mutex_unlock((pthread_mutex_t *)m->impl);
}

fw_status fw_cond_init(fw_cond *c) {
    if (!c) return FW_ERR_INVALID;
    pthread_cond_t *pc = (pthread_cond_t *)malloc(sizeof(*pc));
    if (!pc) return FW_ERR_OOM;
    pthread_cond_init(pc, NULL);
    c->impl = pc;
    return FW_OK;
}

void fw_cond_deinit(fw_cond *c) {
    if (!c || !c->impl) return;
    pthread_cond_destroy((pthread_cond_t *)c->impl);
    free(c->impl);
    c->impl = NULL;
}

void fw_cond_wait(fw_cond *c, fw_mutex *m) {
    if (c && c->impl && m && m->impl) {
        pthread_cond_wait((pthread_cond_t *)c->impl, (pthread_mutex_t *)m->impl);
    }
}

void fw_cond_signal(fw_cond *c) {
    if (c && c->impl) pthread_cond_signal((pthread_cond_t *)c->impl);
}

void fw_cond_broadcast(fw_cond *c) {
    if (c && c->impl) pthread_cond_broadcast((pthread_cond_t *)c->impl);
}

void fw_sleep_ms(uint32_t ms) {
    struct timespec ts;
    ts.tv_sec = (time_t)(ms / 1000);
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

uint64_t fw_monotonic_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000ULL);
}

uint64_t fw_unix_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000ULL);
}
#endif
