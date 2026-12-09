/* clock_gettime and pthread_condattr_setclock under -std=c11. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "plat_thread.h"

#include <stdlib.h>

#ifdef _WIN32

void wpw_lock_init(wpw_lock *l)
{
    InitializeSRWLock(&l->lock);
    InitializeConditionVariable(&l->cond);
}

void wpw_lock_free(wpw_lock *l)
{
    (void)l; /* SRW locks and condition variables hold nothing. */
}

void wpw_lock_take(wpw_lock *l)
{
    AcquireSRWLockExclusive(&l->lock);
}

void wpw_lock_give(wpw_lock *l)
{
    ReleaseSRWLockExclusive(&l->lock);
}

void wpw_lock_signal(wpw_lock *l)
{
    WakeConditionVariable(&l->cond);
}

void wpw_lock_wait(wpw_lock *l, int64_t ms)
{
    DWORD wait = INFINITE;
    if (ms >= 0) {
        /* INFINITE is 0xFFFFFFFF: stay below it. */
        wait = ms > 0x7FFFFFFF ? 0x7FFFFFFF : (DWORD)ms;
    }
    SleepConditionVariableSRW(&l->cond, &l->lock, wait, 0);
}

typedef struct start_arg {
    void (*run)(void *arg);
    void *arg;
} start_arg;

static DWORD WINAPI thread_main(LPVOID p)
{
    start_arg a = *(start_arg *)p;
    free(p);
    a.run(a.arg);
    return 0;
}

bool wpw_thread_start(wpw_thread *t, void (*run)(void *arg), void *arg)
{
    start_arg *a = malloc(sizeof *a);
    if (a == NULL) {
        return false;
    }
    a->run = run;
    a->arg = arg;
    HANDLE h = CreateThread(NULL, 0, thread_main, a, 0, NULL);
    if (h == NULL) {
        free(a);
        return false;
    }
    *t = h;
    return true;
}

void wpw_thread_join(wpw_thread t)
{
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
}

int64_t wpw_monotonic_ms(void)
{
    return (int64_t)GetTickCount64();
}

#else

#include <errno.h>
#include <time.h>

void wpw_lock_init(wpw_lock *l)
{
    pthread_mutex_init(&l->lock, NULL);
    pthread_condattr_t attr;
    pthread_condattr_init(&attr);
    pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
    pthread_cond_init(&l->cond, &attr);
    pthread_condattr_destroy(&attr);
}

void wpw_lock_free(wpw_lock *l)
{
    pthread_cond_destroy(&l->cond);
    pthread_mutex_destroy(&l->lock);
}

void wpw_lock_take(wpw_lock *l)
{
    pthread_mutex_lock(&l->lock);
}

void wpw_lock_give(wpw_lock *l)
{
    pthread_mutex_unlock(&l->lock);
}

void wpw_lock_signal(wpw_lock *l)
{
    pthread_cond_signal(&l->cond);
}

void wpw_lock_wait(wpw_lock *l, int64_t ms)
{
    if (ms < 0) {
        pthread_cond_wait(&l->cond, &l->lock);
        return;
    }
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    ts.tv_sec += (time_t)(ms / 1000);
    ts.tv_nsec += (long)(ms % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec += 1;
        ts.tv_nsec -= 1000000000L;
    }
    pthread_cond_timedwait(&l->cond, &l->lock, &ts);
}

typedef struct start_arg {
    void (*run)(void *arg);
    void *arg;
} start_arg;

static void *thread_main(void *p)
{
    start_arg a = *(start_arg *)p;
    free(p);
    a.run(a.arg);
    return NULL;
}

bool wpw_thread_start(wpw_thread *t, void (*run)(void *arg), void *arg)
{
    start_arg *a = malloc(sizeof *a);
    if (a == NULL) {
        return false;
    }
    a->run = run;
    a->arg = arg;
    if (pthread_create(t, NULL, thread_main, a) != 0) {
        free(a);
        return false;
    }
    return true;
}

void wpw_thread_join(wpw_thread t)
{
    pthread_join(t, NULL);
}

int64_t wpw_monotonic_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

#endif
