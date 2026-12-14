/*
 * The JNI glue (STYLE.md CONV-10: one thin C file).  Kotlin's
 * app.waypoint.CoreBridge calls these on the UI thread; the core runs on
 * the core thread of shell/windows/src/core_thread.c, and the two meet
 * only in the bridge's two queues (CONV-12, ARCH-3; README.md).
 *
 *   nativeStart      opens the host and starts the core thread (once per
 *                    process: the core thread lives as long as the app)
 *   nativePost       one action into the queue; returns its number
 *   nativeTakeScreen the newest screen as bytes (screen_codec.h), or null
 *   nativeExportResult how the last export went (12.1), from that screen
 *
 * The core thread's only call into Kotlin is CoreBridge.onWake(), which
 * posts to the main looper and returns (ARCH-3 item 4).
 *
 * Text from Kotlin comes as JNI's modified UTF-8, which the core takes as
 * it is (waypoint.h, wp_field_changed; CONV-11).
 */
#include <jni.h>
#include <limits.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "bridge.h"
#include "core_thread.h"
#include "host_posix.h"
#include "screen_codec.h"
#include "wtf8.h"

#ifdef __ANDROID__
#include <android/log.h>
#define LOG(...) __android_log_print(ANDROID_LOG_WARN, "waypoint", __VA_ARGS__)
#else
#include <stdio.h>
#define LOG(...) fprintf(stderr, __VA_ARGS__)
#endif

static struct {
    JavaVM *vm;
    jclass bridge_class; /* global reference */
    jmethodID on_wake;
    pthread_key_t detach_key;
    pthread_t ui_thread;
    wpa_host *host;
    wpw_bridge *bridge;
    wpw_core_thread core_thread;
    bool started;
    /* The folder of the last screen taken (1.8: the app watches it); "" when
       none.  UI thread only. */
    char watch_folder[PATH_MAX];
    /* 12.1: the last export the core thread carried out, from the last
       screen taken (snapshot.h).  UI thread only. */
    uint64_t export_seq;
    bool export_ok;
} g;

/* The action codes of CoreBridge.kt (`Act`), in its order.  Kotlin sends
   the index, so a new kind of shell/windows/src/action.h cannot shift
   them; both lists change together. */
static const wpw_action_kind KINDS[] = {
    WPW_ACT_FIELD_CHANGED,
    WPW_ACT_FIELD_ENTER,
    WPW_ACT_SHOW_VIEW,
    WPW_ACT_PREVIOUS_DAY,
    WPW_ACT_NEXT_DAY,
    WPW_ACT_TODAY,
    WPW_ACT_OPEN_TASK,
    WPW_ACT_CLOSE_TASK,
    WPW_ACT_OPEN_PANEL,
    WPW_ACT_CLOSE_PANEL,
    WPW_ACT_OPEN_NOTE,
    WPW_ACT_CLOSE_NOTE,
    WPW_ACT_SET_ICON,
    WPW_ACT_SET_PRIORITY,
    WPW_ACT_TICK,
    WPW_ACT_UNTICK,
    WPW_ACT_DELETE_TASK,
    WPW_ACT_PUT_ON_TODO,
    WPW_ACT_PUT_ON_DAY,
    WPW_ACT_SET_START,
    WPW_ACT_CLEAR_START,
    WPW_ACT_TICK_STEP,
    WPW_ACT_UNTICK_STEP,
    WPW_ACT_DELETE_STEP,
    WPW_ACT_MOVE_STEP,
    WPW_ACT_CHANGE_FOLDER_TAPPED,
    WPW_ACT_CHANGE_FOLDER,
    WPW_ACT_MOVE_TO_NEXT_DAY,
    WPW_ACT_START_TIMER,
    WPW_ACT_STOP_TIMER,
    WPW_ACT_STILL_WORKING,
    WPW_ACT_STOP_NOW,
    WPW_ACT_SAVE_MINUTES_SPENT,
    WPW_ACT_UNDO,
    WPW_ACT_USE_USUAL,
    WPW_ACT_KEEP_LENGTH,
    WPW_ACT_FOLDER_CHANGED,
    WPW_ACT_TIME_PASSED,
    WPW_ACT_PUT_ON_TODAY,
    WPW_ACT_DROP_ON_TODO,
    WPW_ACT_DROP_ON_DAY,
    WPW_ACT_ADD_SUGGESTION,
    WPW_ACT_TAKE_BACK_SUGGESTION,
    WPW_ACT_SHOW_OTHER_SUGGESTIONS,
    WPW_ACT_FOLD_STEPS,
    WPW_ACT_UNFOLD_STEPS,
    WPW_ACT_SET_STEP_ICON,
    WPW_ACT_EXPORT,
    WPW_ACT_PREVIOUS_MONTH,
    WPW_ACT_NEXT_MONTH,
    WPW_ACT_THIS_MONTH,
    WPW_ACT_SHOW_DAY,
    WPW_ACT_OPEN_ADD,
    WPW_ACT_ADD_SET_ICON,
    WPW_ACT_ADD_SET_PRIORITY,
    WPW_ACT_ADD_PUT_ON_TODO,
    WPW_ACT_ADD_PUT_ON_DAY,
    WPW_ACT_ADD_SET_START,
    WPW_ACT_ADD_CLEAR_START,
    WPW_ACT_ADD_DELETE_STEP,
    WPW_ACT_ADD_SAVE,
    WPW_ACT_ADD_CANCEL,
    WPW_ACT_SAVE_TYPED_MINUTES,
};

/* ---- The core thread's side ------------------------------------------------ */

static void detach(void *unused)
{
    (void)unused;
    (*g.vm)->DetachCurrentThread(g.vm);
}

/* Called on the core thread after it put a screen (bridge.h). */
static void wake_ui(void *ctx)
{
    (void)ctx;
    JNIEnv *env = NULL;
    if ((*g.vm)->GetEnv(g.vm, (void **)&env, JNI_VERSION_1_6) == JNI_EDETACHED) {
        if ((*g.vm)->AttachCurrentThread(g.vm, (void *)&env, NULL) != JNI_OK) {
            LOG("core thread cannot attach to the VM\n");
            return;
        }
        /* Detached when the thread ends. */
        pthread_setspecific(g.detach_key, env);
    }
    (*env)->CallStaticVoidMethod(env, g.bridge_class, g.on_wake);
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionDescribe(env);
        (*env)->ExceptionClear(env);
    }
}

/* ---- The UI thread's side ---------------------------------------------- */

static bool on_ui_thread(const char *what)
{
    if (!g.started || !pthread_equal(pthread_self(), g.ui_thread)) {
        LOG("%s: not started, or not on the UI thread\n", what);
        return false;
    }
    return true;
}

/* A copy of a Java string as (modified) UTF-8; NULL for null or no memory. */
static char *copy_text(JNIEnv *env, jstring s)
{
    if (s == NULL) {
        return NULL;
    }
    const char *c = (*env)->GetStringUTFChars(env, s, NULL);
    if (c == NULL) {
        return NULL;
    }
    size_t n = strlen(c) + 1;
    char *t = malloc(n);
    if (t != NULL) {
        memcpy(t, c, n);
    }
    (*env)->ReleaseStringUTFChars(env, s, c);
    return t;
}

/* Into a fixed buffer such as wp_id.text; left all zero when it does not fit. */
static void copy_fixed(JNIEnv *env, jstring s, char *out, size_t cap)
{
    memset(out, 0, cap);
    if (s == NULL) {
        return;
    }
    const char *c = (*env)->GetStringUTFChars(env, s, NULL);
    if (c == NULL) {
        return;
    }
    size_t n = strlen(c);
    if (n < cap) {
        memcpy(out, c, n);
    }
    (*env)->ReleaseStringUTFChars(env, s, c);
}

/* 1.15: the device's name as UTF-16 from Java, in WTF-8 (wtf8.h: an
   emoji stays one character, unlike GetStringUTFChars); "" when null, empty
   or too long for the buffer. */
static void copy_name(JNIEnv *env, jstring s, char *out, size_t cap)
{
    out[0] = '\0';
    if (s == NULL) {
        return;
    }
    jsize n = (*env)->GetStringLength(env, s);
    if (n <= 0 || (size_t)n * 3 >= cap) {
        return;
    }
    const jchar *c = (*env)->GetStringChars(env, s, NULL);
    if (c == NULL) {
        return;
    }
    size_t len = wpw_wtf8_from_utf16((const uint16_t *)c, (size_t)n, out);
    out[len] = '\0';
    (*env)->ReleaseStringChars(env, s, c);
}

JNIEXPORT jboolean JNICALL Java_app_waypoint_CoreBridge_nativeStart(JNIEnv *env, jclass cls,
                                                                    jstring dir,
                                                                    jstring default_folder,
                                                                    jstring device_name)
{
    if (g.started) {
        return JNI_TRUE;
    }
    g.ui_thread = pthread_self();
    if ((*env)->GetJavaVM(env, &g.vm) != JNI_OK || pthread_key_create(&g.detach_key, detach) != 0) {
        return JNI_FALSE;
    }
    g.bridge_class = (*env)->NewGlobalRef(env, cls);
    g.on_wake = (*env)->GetStaticMethodID(env, cls, "onWake", "()V");
    char *d = copy_text(env, dir);
    char *f = copy_text(env, default_folder);
    bool ok = g.bridge_class != NULL && g.on_wake != NULL && d != NULL;
    if (ok) {
        g.host = wpa_host_init(&g.core_thread.host, d, f);
        ok = g.host != NULL;
    }
    free(d);
    free(f);
    if (ok) {
        g.bridge = wpw_bridge_new(wake_ui, NULL);
        ok = g.bridge != NULL;
    }
    if (ok) {
        g.core_thread.bridge = g.bridge;
        g.core_thread.ms_to_next_date = wpa_host_ms_to_next_date;
        g.core_thread.watch_folder = wpa_host_watch_folder;
        g.core_thread.write_file = wpa_host_write_file;
        g.core_thread.ctx = g.host;
        /* 1.15: the core thread gives it to the core after each wp_open. */
        copy_name(env, device_name, g.core_thread.device_name, sizeof g.core_thread.device_name);
        ok = wpw_core_thread_start(&g.core_thread);
    }
    if (!ok) {
        wpw_bridge_free(g.bridge);
        g.bridge = NULL;
        wpa_host_free(g.host);
        g.host = NULL;
        return JNI_FALSE;
    }
    g.started = true;
    return JNI_TRUE;
}

JNIEXPORT jlong JNICALL Java_app_waypoint_CoreBridge_nativePost(
    JNIEnv *env, jclass cls, jint kind, jint field_kind, jstring field_item, jint field_index,
    jstring id, jstring id2, jstring day, jint n, jboolean flag, jint undo_field, jlong stamp_l,
    jlong stamp_c, jstring stamp_d, jstring text, jstring text2)
{
    (void)cls;
    if (!on_ui_thread("post") || kind < 0 || (size_t)kind >= sizeof KINDS / sizeof KINDS[0]) {
        return 0;
    }
    wpw_action a;
    memset(&a, 0, sizeof a);
    a.kind = KINDS[kind];
    a.field.kind = (wp_field_kind)field_kind;
    copy_fixed(env, field_item, a.field.item.text, sizeof a.field.item.text);
    a.field.index = field_index;
    copy_fixed(env, id, a.id.text, sizeof a.id.text);
    copy_fixed(env, id2, a.id2.text, sizeof a.id2.text);
    copy_fixed(env, day, a.day.text, sizeof a.day.text);
    a.n = n;
    a.flag = flag == JNI_TRUE;
    a.undo_field = (wp_undo_field)undo_field;
    a.stamp.l = stamp_l;
    a.stamp.c = stamp_c;
    copy_fixed(env, stamp_d, a.stamp.d, sizeof a.stamp.d);
    a.text = copy_text(env, text);
    a.text2 = copy_text(env, text2);
    if ((text != NULL && a.text == NULL) || (text2 != NULL && a.text2 == NULL)) {
        wpw_action_free(&a); /* no memory: the input is lost, like a failed post */
        return 0;
    }
    return (jlong)wpw_bridge_post(g.bridge, &a);
}

JNIEXPORT jbyteArray JNICALL Java_app_waypoint_CoreBridge_nativeTakeScreen(JNIEnv *env, jclass cls)
{
    (void)cls;
    if (!on_ui_thread("take")) {
        return NULL;
    }
    wpw_snapshot *s = wpw_bridge_take_screen(g.bridge);
    if (s == NULL) {
        return NULL;
    }
    const char *watch = s->watch_folder != NULL ? s->watch_folder : "";
    if (strlen(watch) < sizeof g.watch_folder) {
        memcpy(g.watch_folder, watch, strlen(watch) + 1);
    }
    g.export_seq = s->export_seq;
    g.export_ok = s->export_ok;
    size_t len = 0;
    uint8_t *bytes = wpa_encode_snapshot(s, &len);
    wpw_snapshot_free(s);
    if (bytes == NULL || len > INT32_MAX) {
        free(bytes);
        return NULL;
    }
    jbyteArray out = (*env)->NewByteArray(env, (jsize)len);
    if (out != NULL) {
        (*env)->SetByteArrayRegion(env, out, 0, (jsize)len, (const jbyte *)bytes);
    }
    free(bytes);
    return out;
}

/* 12.1: the last export the core thread carried out, as of the last screen
   taken: its action's number when the file was written whole, minus it
   when not, 0 before any. */
JNIEXPORT jlong JNICALL Java_app_waypoint_CoreBridge_nativeExportResult(JNIEnv *env, jclass cls)
{
    (void)env;
    (void)cls;
    if (!on_ui_thread("export") || g.export_seq > (uint64_t)INT64_MAX) {
        return 0;
    }
    return g.export_ok ? (jlong)g.export_seq : -(jlong)g.export_seq;
}

/* The folder to watch (1.8), from the last screen taken; NULL when none. */
JNIEXPORT jstring JNICALL Java_app_waypoint_CoreBridge_nativeWatchFolder(JNIEnv *env, jclass cls)
{
    (void)cls;
    if (!on_ui_thread("watch") || g.watch_folder[0] == '\0') {
        return NULL;
    }
    return (*env)->NewStringUTF(env, g.watch_folder);
}
