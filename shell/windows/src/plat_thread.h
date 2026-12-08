/*
 * The lock, condition and thread that the two queues of the core thread
 * need (STYLE.md CONV-12, ARCH-3 item 3: the queues are the only locked
 * code).  Win32 on Windows; pthreads elsewhere, so the queues run under
 * ThreadSanitizer on Linux (ARCH-3 item 6).  Nothing but bridge.c and
 * core_thread.c includes this file (tools/thread_check.py).
 */
#ifndef WPW_PLAT_THREAD_H
#define WPW_PLAT_THREAD_H

#include <stdbool.h>
#include <stdint.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
typedef struct wpw_lock {
    SRWLOCK lock;
    CONDITION_VARIABLE cond;
} wpw_lock;
typedef HANDLE wpw_thread;
#else
#include <pthread.h>
typedef struct wpw_lock {
    pthread_mutex_t lock;
    pthread_cond_t cond;
} wpw_lock;
typedef pthread_t wpw_thread;
#endif

void wpw_lock_init(wpw_lock *l);
void wpw_lock_free(wpw_lock *l);
void wpw_lock_take(wpw_lock *l);
void wpw_lock_give(wpw_lock *l);
/* Wakes one waiter of wpw_lock_wait. */
void wpw_lock_signal(wpw_lock *l);
/* Waits with the lock taken, at most `ms` milliseconds (ms >= 0), or
   without limit when ms < 0.  Can return early, also with no signal. */
void wpw_lock_wait(wpw_lock *l, int64_t ms);

bool wpw_thread_start(wpw_thread *t, void (*run)(void *arg), void *arg);
void wpw_thread_join(wpw_thread t);

/* Milliseconds of a clock that never goes back, for timeouts only. */
int64_t wpw_monotonic_ms(void);

#endif
