/*
 * waypoint.exe: the window, its event loop, and the UI thread's side of
 * the two queues (STYLE.md CONV-12).  The UI thread lays out and draws
 * the newest screen the core thread sent, turns clicks and typing into
 * actions, and calls nothing of the core (tools/thread_check.py).
 *
 *   waypoint.exe                the app
 *   waypoint.exe --smoke DIR    the smoke test: clicks through the views
 *                               by a fixed script, writes a PNG of each
 *                               to DIR, exits 0 (README.md)
 *   waypoint.exe --install      Start Menu and Startup shortcuts (install.c)
 *   waypoint.exe --uninstall
 *   waypoint.exe --probe        exits with WPW_PROBE_EXIT: the updater's
 *                               check that a downloaded exe starts
 *   waypoint.exe --update-fetch DIR --as TAG   the update check (updater.c)
 *
 * For tests only: --data DIR runs the app with its app-private storage in
 * DIR\Waypoint; --install-root DIR installs into DIR; with --data,
 * "--as TAG" makes the app take TAG as its own release tag
 * (tests/test_desktop.c).
 */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>

#include <dwmapi.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <windowsx.h>

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bridge.h"
#include "core_thread.h"
#include "desk.h"
#include "drag.h"
#include "fit.h"
#include "host_win.h"
#include "render.h"
#include "startup.h"
#include "resource.h"
#include "ui.h"
#include "update.h"
#include "wtf8.h"

/* The release tag of this build (update.h), set by CI for the builds it
   publishes; other builds have none and never update. */
#ifndef WPW_RELEASE
#define WPW_RELEASE ""
#endif

#define WM_APP_SCREEN (WM_APP + 1)
#define WM_APP_RELAYOUT (WM_APP + 16) /* after unfocus(): callers may still hold hits */
#define EDIT_ID 100
#define SMOKE_TIMER 1
#define WATCH_TIMER 2
#define DRAG_TIMER 3 /* scrolls while a drag is held near an edge */
#define UPDATE_TIMER 4
#define UPDATE_EVERY_MS (24 * 3600 * 1000) /* then daily */
#define DRAG_TIMER_MS 30
#define DRAG_EDGE 48.0f /* DIPs from the top or bottom of a column */
#define DRAG_SCROLL_MAX 18.0f
#define WATCH_QUIET_MS 250 /* a burst of folder changes becomes one read pass */
#define CLASS_NAME WPW_WINDOW_CLASS

/* GetDpiForWindow: Windows 10 1607 and later, so looked up at run time. */
typedef UINT(WINAPI *dpi_for_window)(HWND);

typedef enum focus_kind { FOCUS_NONE = 0, FOCUS_FIELD, FOCUS_START } focus_kind;

typedef struct app {
    HWND hwnd;
    HWND edit;
    WNDPROC edit_proc;
    HFONT edit_font;
    HBRUSH edit_brush;
    wpw_colour edit_bg; /* what lies under the edit control: edit_brush is of this colour */
    HBRUSH bg_brush;    /* the window class's: what a resize uncovers first */
    wpw_render *render;
    wpw_bridge *bridge;
    wpw_core_thread core;
    wpw_host_win *host;
    bool core_running;
    wpw_snapshot *snap; /* the screen drawn now; NULL before the first */
    uint64_t last_sent; /* sequence number of the last action posted */
    wpw_layout layout;
    wpw_ui_state st;
    float dpi;
    float width, height; /* client area in DIPs */
    /* The field being typed in. */
    focus_kind focus;
    wp_field field;
    wp_id start_task;
    bool start_add;  /* the start field is the add sheet's (3.12), not a task's */
    char *edit_text; /* WTF-8 of the field as the user last saw it */
    bool syncing;    /* setting the text from the screen: not input */
    /* --smoke */
    const wchar_t *smoke_dir;
    int smoke_step;
    uint64_t smoke_wait;
    unsigned smoke_seeded; /* bit n: step n typed its sample data */
    int exit_code;
    /* The desktop around the window (desk.h). */
    const wchar_t *data_root; /* --smoke DIR or --data DIR; NULL: %LOCALAPPDATA% */
    bool shown;               /* shown at the first screen that is not an exit */
    int show_cmd;
    wpw_watch watch;
    unsigned watch_passes; /* WPW_ACT_FOLDER_CHANGED posted by the watch */
    wchar_t placement_path[MAX_PATH + 32];
    wchar_t private_dir[MAX_PATH]; /* where startup.log goes; "" when unknown */
    bool maximized;
    int hover_band;      /* wpw_layout_band under the pointer, or -1 */
    bool tracking_leave; /* TrackMouseEvent asked for WM_MOUSELEAVE */
    /* Updates (updater.c): this build's tag, the update folder, the check
       running now, and Restart was clicked. */
    char release[WPW_UPDATE_TAG_CAP];
    wchar_t update_dir[MAX_PATH + 32];
    HANDLE update_check;
    bool restart;
    /* 12.1: the WPW_ACT_EXPORT waiting for its result (0: none). */
    uint64_t export_seq;
} app;

static app g;

/* --smoke: a line to DIR\smoke.log, and to the console when there is one
   (a GUI program's stdout goes nowhere under Wine or Start-Process). */
static FILE *smoke_log;

static void say(const wchar_t *fmt, ...)
{
    va_list ap;
    if (smoke_log != NULL) {
        va_start(ap, fmt);
        vfwprintf(smoke_log, fmt, ap);
        va_end(ap);
        fflush(smoke_log);
    }
    va_start(ap, fmt);
    vfwprintf(stderr, fmt, ap);
    va_end(ap);
}

/* --smoke: a crash logs its code, the faulting module and an unwound stack
 * (module+offset per frame) before the process dies, so a fault on a
 * machine with no debugger (Wine in CI) still says where it happened. */
static void say_address(const wchar_t *what, DWORD64 pc)
{
    HMODULE mod = NULL;
    wchar_t name[MAX_PATH] = L"?";
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)(uintptr_t)pc, &mod)) {
        GetModuleFileNameW(mod, name, MAX_PATH);
    }
    const wchar_t *base = wcsrchr(name, L'\\');
    say(L"smoke:   %ls %ls+0x%llx\n", what, base != NULL ? base + 1 : name,
        (unsigned long long)(pc - (DWORD64)(uintptr_t)mod));
}

static LONG CALLBACK smoke_crash(EXCEPTION_POINTERS *ep)
{
    DWORD code = ep->ExceptionRecord->ExceptionCode;
    if (code < 0xC0000000u) {
        return EXCEPTION_CONTINUE_SEARCH; /* debug output, C++ throws, ... */
    }
    say(L"smoke: crash 0x%08lx on thread %lu\n", (unsigned long)code,
        (unsigned long)GetCurrentThreadId());
    if (code == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2) {
        say(L"smoke:   %ls 0x%llx\n",
            ep->ExceptionRecord->ExceptionInformation[0] ? L"writing" : L"reading",
            (unsigned long long)ep->ExceptionRecord->ExceptionInformation[1]);
    }
#if defined(_M_X64) || defined(__x86_64__)
    CONTEXT c = *ep->ContextRecord;
    for (int i = 0; i < 32 && c.Rip != 0; i++) {
        say_address(i == 0 ? L"at" : L"from", c.Rip);
        DWORD64 image = 0;
        PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &image, NULL);
        if (f == NULL) { /* a leaf function: the return address is on top */
            c.Rip = *(DWORD64 *)(uintptr_t)c.Rsp;
            c.Rsp += 8;
        } else {
            void *data = NULL;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, c.Rip, f, &c, &data, &frame, NULL);
        }
    }
#else
    say_address(L"at", (DWORD64)(uintptr_t)ep->ExceptionRecord->ExceptionAddress);
#endif
    return EXCEPTION_CONTINUE_SEARCH;
}

/* A fatal start-up error: a message box, or in --smoke a log line. */
static int fail(const wchar_t *text)
{
    if (g.smoke_dir != NULL) {
        say(L"smoke: %ls (error %lu)\n", text, (unsigned long)GetLastError());
        return 5;
    }
    MessageBoxW(g.hwnd, text, L"Waypoint", MB_OK | MB_ICONERROR);
    return 1;
}

/* ---- Actions --------------------------------------------------------------- */

static char *dup_text(const char *s)
{
    if (s == NULL) {
        return NULL;
    }
    size_t n = strlen(s) + 1;
    char *t = malloc(n);
    if (t != NULL) {
        memcpy(t, s, n);
    }
    return t;
}

static void post(wpw_action *a)
{
    uint64_t seq = wpw_bridge_post(g.bridge, a);
    if (seq != 0) {
        g.last_sent = seq;
    }
}

static void post_kind(wpw_action_kind kind)
{
    wpw_action a;
    memset(&a, 0, sizeof a);
    a.kind = kind;
    post(&a);
}

/* ---- Layout ------------------------------------------------------------- */

static void relayout(void)
{
    wpw_measure m = wpw_render_measure(g.render);
    float max = 0;
    for (int pass = 0; pass < 2; pass++) {
        wpw_layout_build(&g.layout, g.snap != NULL ? &g.snap->screen : NULL, &g.st, g.width,
                         g.height, &m);
        /* Keep scrolling inside the content, then lay out again if it moved. */
        max = g.layout.content_height - g.layout.view_height;
        float pmax = g.layout.pane_height - g.layout.pane.h;
        float smax = g.layout.side_height - g.layout.sidebar.h;
        float s = g.st.scroll > max ? max : g.st.scroll;
        float p = g.st.pane_scroll > pmax ? pmax : g.st.pane_scroll;
        float d = g.st.side_scroll > smax ? smax : g.st.side_scroll;
        s = s < 0 ? 0 : s;
        p = p < 0 ? 0 : p;
        d = d < 0 ? 0 : d;
        if (s == g.st.scroll && p == g.st.pane_scroll && d == g.st.side_scroll) {
            break;
        }
        g.st.scroll = s;
        g.st.pane_scroll = p;
        g.st.side_scroll = d;
    }
    if (g.layout.sidebar_docked) {
        g.st.drawer = false; /* the window grew: it docks, and stays so (fit.h) */
    }
}

static int px(float dip)
{
    return (int)(dip * g.dpi / 96.0f + 0.5f);
}

/* ---- The text field ------------------------------------------------------- */

static char *edit_wtf8(void)
{
    int n = GetWindowTextLengthW(g.edit);
    wchar_t *w = malloc(((size_t)n + 1) * sizeof *w);
    if (w == NULL) {
        return NULL;
    }
    n = GetWindowTextW(g.edit, w, n + 1);
    size_t len = wpw_wtf8_from_utf16((const uint16_t *)w, (size_t)n, NULL);
    char *s = malloc(len + 1);
    if (s != NULL) {
        wpw_wtf8_from_utf16((const uint16_t *)w, (size_t)n, s);
        s[len] = '\0';
    }
    free(w);
    return s;
}

static void set_edit_text(const char *utf8)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    wchar_t *w = n > 0 ? malloc((size_t)n * sizeof *w) : NULL;
    if (w == NULL) {
        return;
    }
    MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, n);
    g.syncing = true;
    SetWindowTextW(g.edit, w);
    SendMessageW(g.edit, EM_SETSEL, (WPARAM)(n - 1), (LPARAM)(n - 1));
    g.syncing = false;
    free(w);
    free(g.edit_text);
    g.edit_text = dup_text(utf8);
}

static bool same_field(wp_field a, wp_field b)
{
    return a.kind == b.kind && a.index == b.index && strcmp(a.item.text, b.item.text) == 0;
}

static void unfocus(void)
{
    g.focus = FOCUS_NONE;
    if (g.st.typing || g.st.inserting) {
        g.st.typing = false;
        g.st.inserting = false; /* the row of a clicked "+" goes with its focus */
        PostMessageW(g.hwnd, WM_APP_RELAYOUT, 0, 0);
    }
    ShowWindow(g.edit, SW_HIDE);
    SetFocus(g.hwnd);
}

static void make_edit_font(void)
{
    if (g.edit_font != NULL) {
        DeleteObject(g.edit_font);
    }
    g.edit_font = CreateFontW(-px(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                              DEFAULT_PITCH, L"Figtree");
    SendMessageW(g.edit, WM_SETFONT, (WPARAM)g.edit_font, TRUE);
}

static COLORREF theme_colour(wpw_colour k);

/* Puts the edit control over the hit area of the focused field, with the
   screen's content when nothing the user did is still waiting (0.7: the
   core owns the content; a number field's is filtered by it). */
static void place_edit(void)
{
    if (g.focus == FOCUS_NONE) {
        return;
    }
    const wpw_hit *found = NULL;
    for (size_t i = 0; i < g.layout.hit_count; i++) {
        const wpw_hit *h = &g.layout.hits[i];
        if ((g.focus == FOCUS_FIELD && h->kind == WPW_HIT_FIELD && same_field(h->field, g.field)) ||
            (g.focus == FOCUS_START && h->kind == WPW_HIT_START)) {
            found = h;
        }
    }
    if (found == NULL || !found->enabled) {
        unfocus();
        return;
    }
    if (g.edit_bg != found->bg) {
        g.edit_bg = found->bg;
        if (g.edit_brush != NULL) {
            DeleteObject(g.edit_brush);
        }
        g.edit_brush = CreateSolidBrush(theme_colour(g.edit_bg));
        InvalidateRect(g.edit, NULL, TRUE);
    }
    int x = px(found->r.x + 12), y = px(found->r.y + 1);
    int w = px(found->r.w - 24), h = px(found->r.h - 2);
    int line = px(20);
    SetWindowPos(g.edit, HWND_TOP, x, y + (h - line) / 2, w, line, SWP_SHOWWINDOW);
    bool waiting = g.snap != NULL && g.snap->seq < g.last_sent;
    if (g.focus == FOCUS_FIELD && !waiting &&
        (g.edit_text == NULL || strcmp(g.edit_text, found->content) != 0)) {
        set_edit_text(found->content);
    }
}

static void focus_hit(const wpw_hit *h)
{
    if (g.st.inserting && !(h->kind == WPW_HIT_FIELD && h->field.kind == WP_FIELD_CREATE_TASK &&
                            h->field.index == g.st.insert_index)) {
        g.st.inserting = false; /* another field: the row of the "+" goes */
    }
    g.focus = h->kind == WPW_HIT_START ? FOCUS_START : FOCUS_FIELD;
    g.field = h->field;
    g.start_task = h->action.id;
    g.start_add = h->action.kind == WPW_ACT_ADD_SET_START;
    set_edit_text(h->content != NULL ? h->content : "");
    /* The layout draws the field typed in without its own text (ui.h);
       `h` is the old layout's, so nothing reads it after this. */
    g.st.typing = g.focus == FOCUS_FIELD;
    g.st.typing_field = g.field;
    relayout();
    InvalidateRect(g.hwnd, NULL, FALSE);
    place_edit();
    if (g.focus != FOCUS_NONE) {
        SetFocus(g.edit);
    }
}

/* Each change of the text is input (0.7), reported with the text it had
   before when an action is still waiting (waypoint.h, wp_field_changed). */
static void edit_changed(void)
{
    if (g.syncing || g.focus != FOCUS_FIELD) {
        return;
    }
    char *now = edit_wtf8();
    if (now == NULL) {
        return;
    }
    wpw_action a;
    memset(&a, 0, sizeof a);
    a.kind = WPW_ACT_FIELD_CHANGED;
    a.field = g.field;
    a.text = dup_text(now);
    bool waiting = g.snap != NULL && g.snap->seq < g.last_sent;
    a.text2 = waiting ? dup_text(g.edit_text != NULL ? g.edit_text : "") : NULL;
    post(&a);
    free(g.edit_text);
    g.edit_text = now;
}

static void edit_enter(void)
{
    if (g.focus == FOCUS_FIELD) {
        wpw_action a;
        memset(&a, 0, sizeof a);
        a.kind = WPW_ACT_FIELD_ENTER;
        a.field = g.field;
        /* The field of a clicked "+": the task goes before that card
           (core_thread.c). */
        if (g.field.kind == WP_FIELD_CREATE_TASK && g.st.inserting &&
            g.st.insert_index == g.field.index && g.st.insert_has_before) {
            a.flag = true;
            a.id2 = g.st.insert_before;
        }
        post(&a);
    } else if (g.focus == FOCUS_START) {
        char *t = edit_wtf8();
        int minutes;
        wpw_action a;
        memset(&a, 0, sizeof a);
        a.id = g.start_task;
        if (t != NULL && t[0] == '\0') {
            a.kind = g.start_add ? WPW_ACT_ADD_CLEAR_START : WPW_ACT_CLEAR_START;
            post(&a);
        } else if (wpw_parse_time(t, &minutes)) {
            a.kind = g.start_add ? WPW_ACT_ADD_SET_START : WPW_ACT_SET_START;
            a.n = minutes;
            post(&a);
        }
        free(t);
        unfocus();
    }
}

static LRESULT CALLBACK edit_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_KEYDOWN && wp == VK_RETURN) {
        edit_enter();
        return 0;
    }
    if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
        unfocus();
        return 0;
    }
    if (msg == WM_CHAR && (wp == '\r' || wp == 27)) {
        return 0; /* no beep */
    }
    return CallWindowProcW(g.edit_proc, h, msg, wp, lp);
}

/* ---- Clicks ------------------------------------------------------------- */

static void pick_folder(void)
{
    post_kind(WPW_ACT_CHANGE_FOLDER_TAPPED);
    IFileOpenDialog *d = NULL;
    if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
                                &IID_IFileOpenDialog, (void **)&d))) {
        return;
    }
    DWORD opts = 0;
    d->lpVtbl->GetOptions(d, &opts);
    d->lpVtbl->SetOptions(d, opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    IShellItem *item = NULL;
    PWSTR path = NULL;
    /* A cancelled picker is reported as nothing more (waypoint.h, 3.10). */
    if (SUCCEEDED(d->lpVtbl->Show(d, g.hwnd)) && SUCCEEDED(d->lpVtbl->GetResult(d, &item)) &&
        SUCCEEDED(item->lpVtbl->GetDisplayName(item, SIGDN_FILESYSPATH, &path))) {
        size_t n = wcslen(path);
        size_t len = wpw_wtf8_from_utf16((const uint16_t *)path, n, NULL);
        wpw_action a;
        memset(&a, 0, sizeof a);
        a.kind = WPW_ACT_CHANGE_FOLDER;
        a.text = malloc(len + 1);
        if (a.text != NULL) {
            wpw_wtf8_from_utf16((const uint16_t *)path, n, a.text);
            a.text[len] = '\0';
            post(&a);
        }
        CoTaskMemFree(path);
    }
    if (item != NULL) {
        item->lpVtbl->Release(item);
    }
    d->lpVtbl->Release(d);
}

/* 12.1: "Export…": the save dialog offers "Waypoint <today>.csv"; the
   core thread writes the file and the next screen says how it went. */
static void export_csv(void)
{
    IFileSaveDialog *d = NULL;
    if (FAILED(CoCreateInstance(&CLSID_FileSaveDialog, NULL, CLSCTX_INPROC_SERVER,
                                &IID_IFileSaveDialog, (void **)&d))) {
        g.st.export_note = "Could not export";
        relayout();
        InvalidateRect(g.hwnd, NULL, FALSE);
        return;
    }
    static const COMDLG_FILTERSPEC types[1] = {{L"CSV (comma separated)", L"*.csv"}};
    d->lpVtbl->SetFileTypes(d, 1, types);
    d->lpVtbl->SetDefaultExtension(d, L"csv");
    wchar_t name[64];
    SYSTEMTIME t; /* <today>: the device's local date (0.1) */
    GetLocalTime(&t);
    swprintf(name, 64, L"Waypoint %04u-%02u-%02u.csv", (unsigned)t.wYear, (unsigned)t.wMonth,
             (unsigned)t.wDay);
    d->lpVtbl->SetFileName(d, name);
    DWORD opts = 0;
    d->lpVtbl->GetOptions(d, &opts);
    d->lpVtbl->SetOptions(d, opts | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT);
    IShellItem *item = NULL;
    PWSTR path = NULL;
    /* Cancelled: nothing happens (12.1). */
    if (SUCCEEDED(d->lpVtbl->Show(d, g.hwnd)) && SUCCEEDED(d->lpVtbl->GetResult(d, &item)) &&
        SUCCEEDED(item->lpVtbl->GetDisplayName(item, SIGDN_FILESYSPATH, &path))) {
        size_t n = wcslen(path);
        size_t len = wpw_wtf8_from_utf16((const uint16_t *)path, n, NULL);
        wpw_action a;
        memset(&a, 0, sizeof a);
        a.kind = WPW_ACT_EXPORT;
        a.text = malloc(len + 1);
        if (a.text != NULL) {
            wpw_wtf8_from_utf16((const uint16_t *)path, n, a.text);
            a.text[len] = '\0';
            uint64_t seq = wpw_bridge_post(g.bridge, &a);
            if (seq != 0) {
                g.last_sent = seq;
                g.export_seq = seq;
                g.st.export_note = NULL;
            }
        }
        CoTaskMemFree(path);
    }
    if (item != NULL) {
        item->lpVtbl->Release(item);
    }
    d->lpVtbl->Release(d);
}

static void toggle_theme(void);
static void set_pref(const wchar_t *name, DWORD v);
static void toggle_sidebar(void);
static void set_days_view(int view);

static void relayout_paint(void)
{
    relayout();
    place_edit();
    InvalidateRect(g.hwnd, NULL, FALSE);
}

/* A "+" between cards: its part's create field comes at that spot and
   takes the focus. */
static void start_insert(const wpw_hit *h)
{
    g.st.inserting = true;
    g.st.insert_index = h->action.n;
    g.st.insert_has_before = h->action.flag;
    g.st.insert_before = h->action.id2;
    g.st.hover = false;
    relayout();
    for (size_t i = 0; i < g.layout.hit_count; i++) {
        const wpw_hit *f = &g.layout.hits[i];
        if (f->kind == WPW_HIT_FIELD && f->field.kind == WP_FIELD_CREATE_TASK &&
            f->field.index == g.st.insert_index && f->enabled) {
            focus_hit(f);
            return;
        }
    }
    g.st.inserting = false;
    relayout_paint();
}

/* The "+" of a To-do group's heading: the group opens if it was folded,
   and its input takes the focus. */
static void add_todo(int prio, bool enabled)
{
    static const char *const headings[WP_PRIO_COUNT] = {"To-do", "Low", "Medium", "High"};
    if (!enabled || prio < 0 || prio >= WP_PRIO_COUNT) {
        return;
    }
    unsigned bit = wpw_todo_bit(headings[prio]);
    if (g.st.todo_folded & bit) {
        g.st.todo_folded &= ~bit;
        set_pref(L"TodoFolded", g.st.todo_folded);
    }
    relayout();
    for (size_t i = 0; i < g.layout.hit_count; i++) {
        const wpw_hit *f = &g.layout.hits[i];
        if (f->kind == WPW_HIT_FIELD && f->field.kind == WP_FIELD_CREATE_TODO &&
            f->field.index == prio && f->enabled) {
            focus_hit(f);
            return;
        }
    }
    InvalidateRect(g.hwnd, NULL, FALSE);
}

static void click(float x, float y)
{
    const wpw_hit *h = wpw_layout_hit(&g.layout, x, y);
    /* An open menu: a click outside it only closes it. */
    if (g.st.menu != WPW_MENU_NONE && (h == NULL || !h->in_menu) &&
        (h == NULL || h->kind != WPW_HIT_MENU || h->delta != g.st.menu)) {
        g.st.menu = WPW_MENU_NONE;
        g.st.menu_month = 0;
        relayout_paint();
        return;
    }
    if (h == NULL) {
        if (g.focus != FOCUS_NONE) {
            unfocus();
        }
        return;
    }
    if (h->kind == WPW_HIT_FIELD || h->kind == WPW_HIT_START) {
        if (h->enabled) {
            focus_hit(h);
        }
        return;
    }
    if (h->kind == WPW_HIT_ADD_TODO) {
        add_todo(h->delta, h->enabled);
        return;
    }
    if (g.focus != FOCUS_NONE) {
        unfocus();
    }
    switch (h->kind) {
    case WPW_HIT_ACTION: {
        wpw_action a = h->action;
        a.text = dup_text(h->arg);
        a.text2 = dup_text(h->arg2);
        /* The task view's Date and Time of day show where it was put
           while no day shown holds it (ui.h). */
        if (a.kind == WPW_ACT_PUT_ON_DAY || a.kind == WPW_ACT_PUT_ON_TODO) {
            g.st.placed_task = a.id;
            g.st.placed_day = a.day;
            g.st.placed_part = a.kind == WPW_ACT_PUT_ON_DAY ? a.n : -1;
        }
        bool closes = h->in_menu;
        post(&a);
        if (closes) {
            g.st.menu = WPW_MENU_NONE;
            g.st.menu_month = 0;
            relayout_paint();
        }
        break;
    }
    case WPW_HIT_MENU:
        if (h->delta >= 0) {
            bool same =
                g.st.menu == h->delta && (h->delta != WPW_MENU_STEP_ICON ||
                                          strcmp(g.st.menu_step.text, h->action.id.text) == 0);
            g.st.menu = same ? WPW_MENU_NONE : h->delta;
            g.st.menu_step = h->action.id;
            g.st.menu_month = 0;
            relayout_paint();
        }
        break;
    case WPW_HIT_MONTH:
        g.st.menu_month += h->delta;
        relayout_paint();
        break;
    case WPW_HIT_INSERT:
        start_insert(h);
        break;
    case WPW_HIT_PICK_FOLDER:
        pick_folder();
        break;
    case WPW_HIT_EXPORT:
        export_csv();
        break;
    case WPW_HIT_THEME:
        toggle_theme();
        break;
    case WPW_HIT_SIDEBAR:
        toggle_sidebar();
        break;
    case WPW_HIT_DAYS:
        /* From the Month view (10.9) the switch goes back to the days, laid out this way. */
        if (g.snap != NULL && g.snap->screen.view == WP_VIEW_MONTH) {
            wpw_action a;
            memset(&a, 0, sizeof a);
            a.kind = WPW_ACT_SHOW_VIEW;
            a.n = WP_VIEW_DAY;
            post(&a);
        }
        set_days_view(h->delta);
        break;
    case WPW_HIT_FOLD:
        g.st.todo_folded ^= (unsigned)h->delta;
        set_pref(L"TodoFolded", g.st.todo_folded);
        relayout();
        place_edit();
        InvalidateRect(g.hwnd, NULL, FALSE);
        break;
    case WPW_HIT_RESTART:
        PostMessageW(g.hwnd, WPW_MSG_TEST_RESTART, 0, 0);
        break;
    case WPW_HIT_LATER:
        g.st.update_ready = false; /* it is put in at the next start */
        relayout_paint();
        break;
    case WPW_HIT_FIELD:
    case WPW_HIT_START:
    case WPW_HIT_ADD_TODO:
        break;
    }
}

/* The pointer moved (x < 0: it left the window): a "+" shows on the band
   between cards under it (ui.h); the layout is built again only when
   that band changes. */
static void hover_at(float x, float y);

static void hover_to(float x, float y)
{
    if (x >= 0 && !g.tracking_leave) {
        TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, g.hwnd, 0};
        g.tracking_leave = TrackMouseEvent(&t) != FALSE;
    }
    int band = x >= 0 ? wpw_layout_band(&g.layout, x, y) : -1;
    g.st.hover = x >= 0;
    g.st.hover_x = x;
    g.st.hover_y = y;
    if (band != g.hover_band) {
        g.hover_band = band;
        relayout_paint();
    }
    hover_at(x, y);
}

/* ---- Drag and drop (drag.h) ---------------------------------------------- */

static float dip(int pixels)
{
    return (float)pixels * 96.0f / g.dpi;
}

/* The To-do card under the mouse shows its quick controls (ui.h, hover);
   (-1, -1) when the mouse left the window.  Called by hover_to. */
static void hover_at(float x, float y)
{
    wp_id id;
    memset(&id, 0, sizeof id);
    bool on = x >= 0 && wpw_layout_todo_at(&g.layout, x, y, &id);
    if (on == g.st.todo_hovering && (!on || memcmp(&id, &g.st.todo_hover, sizeof id) == 0)) {
        return;
    }
    g.st.todo_hovering = on;
    g.st.todo_hover = id;
    relayout();
    InvalidateRect(g.hwnd, NULL, FALSE);
}

/* The drag distance of the system, in DIPs. */
static float drag_distance(void)
{
    int cx = GetSystemMetrics(SM_CXDRAG);
    float d = cx > 0 ? dip(cx) : WPW_DRAG_DISTANCE;
    return d > 0 ? d : WPW_DRAG_DISTANCE;
}

static void drag_cursor(void)
{
    SetCursor(LoadCursorW(NULL, g.layout.drop_ok ? IDC_SIZEALL : IDC_NO));
}

/* Ends a drag without a drop: Esc, a lost capture, the item gone. */
static void drag_stop(void)
{
    bool dragging = g.st.drag.phase == WPW_DRAG_DRAGGING;
    wpw_drag_cancel(&g.st.drag);
    KillTimer(g.hwnd, DRAG_TIMER);
    wpw_drag_overlay(&g.layout, &g.st.drag);
    if (GetCapture() == g.hwnd) {
        ReleaseCapture();
    }
    if (dragging) {
        InvalidateRect(g.hwnd, NULL, FALSE);
    }
}

static void press(float x, float y)
{
    if (g.snap != NULL && wpw_drag_press(&g.st.drag, &g.layout, x, y)) {
        SetCapture(g.hwnd); /* the release comes here even off the window */
        return;
    }
    click(x, y);
}

static void drag_to(float x, float y)
{
    bool was = g.st.drag.phase == WPW_DRAG_DRAGGING;
    if (!wpw_drag_move(&g.st.drag, x, y, drag_distance())) {
        return;
    }
    if (!was) {
        if (g.focus != FOCUS_NONE) {
            unfocus();
        }
        SetTimer(g.hwnd, DRAG_TIMER, DRAG_TIMER_MS, NULL);
    }
    wpw_drag_overlay(&g.layout, &g.st.drag);
    drag_cursor();
    InvalidateRect(g.hwnd, NULL, FALSE);
}

static void release(void)
{
    KillTimer(g.hwnd, DRAG_TIMER);
    wpw_action a = g.layout.drop_action;
    float x = g.st.drag.press_x, y = g.st.drag.press_y;
    wpw_drag_end end = wpw_drag_release(&g.st.drag, &g.layout);
    if (GetCapture() == g.hwnd) {
        ReleaseCapture();
    }
    if (end == WPW_DRAG_END_NONE) {
        return;
    }
    wpw_drag_overlay(&g.layout, &g.st.drag);
    if (end == WPW_DRAG_END_CLICK) {
        click(x, y);
        return;
    }
    if (end == WPW_DRAG_END_DROP) {
        a.text = NULL;
        a.text2 = NULL;
        post(&a);
    }
    InvalidateRect(g.hwnd, NULL, FALSE);
}

/* Held near the top or the bottom of the main column or the pane: scroll
   it, faster nearer the edge, so a card reaches a part out of view. */
static void drag_scroll(void)
{
    if (g.st.drag.phase != WPW_DRAG_DRAGGING) {
        KillTimer(g.hwnd, DRAG_TIMER);
        return;
    }
    float x = g.st.drag.x, y = g.st.drag.y;
    bool in_pane = g.layout.pane.w > 0 && x >= g.layout.pane.x;
    float top = in_pane ? g.layout.pane.y : g.height - g.layout.view_height;
    float d = 0;
    if (y < top + DRAG_EDGE) {
        d = -(top + DRAG_EDGE - y) / DRAG_EDGE * DRAG_SCROLL_MAX;
    } else if (y > g.height - DRAG_EDGE) {
        d = (y - (g.height - DRAG_EDGE)) / DRAG_EDGE * DRAG_SCROLL_MAX;
    }
    if (d < -DRAG_SCROLL_MAX) {
        d = -DRAG_SCROLL_MAX;
    }
    if (d > DRAG_SCROLL_MAX) {
        d = DRAG_SCROLL_MAX;
    }
    if (d == 0) {
        return;
    }
    float *scroll = in_pane ? &g.st.pane_scroll : &g.st.scroll;
    float before = *scroll;
    *scroll += d;
    relayout();
    if (*scroll != before) {
        place_edit();
        drag_cursor();
        InvalidateRect(g.hwnd, NULL, FALSE);
    }
}

/* ---- Screens ------------------------------------------------------------- */

static void take_screen(void)
{
    wpw_snapshot *s = wpw_bridge_take_screen(g.bridge);
    if (s == NULL) {
        return;
    }
    if (s->status != WP_OK) {
        /* The core ended (waypoint.h): show its text, if any, then go. */
        if (s->exit_message != NULL && g.smoke_dir == NULL) {
            int n = MultiByteToWideChar(CP_UTF8, 0, s->exit_message, -1, NULL, 0);
            wchar_t *w = n > 0 ? malloc((size_t)n * sizeof *w) : NULL;
            if (w != NULL) {
                MultiByteToWideChar(CP_UTF8, 0, s->exit_message, -1, w, n);
                MessageBoxW(g.hwnd, w, L"Waypoint", MB_OK | MB_ICONERROR);
                free(w);
            }
        }
        if (g.smoke_dir != NULL) {
            say(L"smoke: the core ended with status %d\n", (int)s->status);
        }
        g.exit_code = g.smoke_dir != NULL ? 3 : 0;
        wpw_snapshot_free(s);
        DestroyWindow(g.hwnd);
        return;
    }
    const wp_screen *old = g.snap != NULL ? &g.snap->screen : NULL;
    if (old == NULL || old->task == NULL || s->screen.task == NULL ||
        strcmp(old->task->task.text, s->screen.task->task.text) != 0 ||
        (old->add == NULL) != (s->screen.add == NULL)) {
        g.st.menu = WPW_MENU_NONE;
        g.st.menu_month = 0;
        g.st.pane_scroll = 0;
    }
    if (old == NULL || old->view != s->screen.view ||
        strcmp(old->days[0].day.text, s->screen.days[0].day.text) != 0) {
        g.st.scroll = 0;
    }
    if (s->screen.view == WP_VIEW_DAY) {
        g.st.last_day = s->screen.days[0].day;
    }
    if (s->screen.view != WP_VIEW_SETTINGS) {
        g.st.export_note = NULL; /* said once, in Settings */
    }
    if (g.export_seq != 0 && s->export_seq >= g.export_seq) {
        g.st.export_note =
            s->export_seq == g.export_seq && s->export_ok ? "Exported" : "Could not export";
        g.export_seq = 0;
    }
    wpw_snapshot_free(g.snap);
    g.snap = s;
    wpw_startup_mark(WPW_START_SCREEN, NULL, NULL, NULL, 0);
    wpw_watch_arm(&g.watch, s->watch_folder);
    relayout();
    if (g.layout.drag_lost) {
        drag_stop(); /* the dragged card or step left the screen */
    }
    place_edit();
    InvalidateRect(g.hwnd, NULL, FALSE);
    /* Shown only now: a second process that the core sends away (1.13)
       never showed anything.  --smoke draws without showing. */
    if (!g.shown && g.smoke_dir == NULL) {
        g.shown = true;
        ShowWindow(g.hwnd, g.show_cmd);
        UpdateWindow(g.hwnd);
    }
}

/* ---- The smoke test ------------------------------------------------------ */

/* One step: the PNG of the screen now, then the next action.  The steps
   go through every view, the task view and the panel of the stub core. */
/* --smoke on a folder with nothing in it (the real core starts on an empty
   one): the steps type what they show, through the fields a user types in,
   so the run also checks that input reaches the core and comes back. */
static void smoke_type(wp_field_kind kind, int index, const char *text)
{
    wpw_action a;
    memset(&a, 0, sizeof a);
    a.kind = WPW_ACT_FIELD_CHANGED;
    a.field.kind = kind;
    a.field.index = index;
    a.text = _strdup(text);
    if (a.text == NULL) {
        return;
    }
    post(&a);
    memset(&a, 0, sizeof a);
    a.kind = WPW_ACT_FIELD_ENTER;
    a.field.kind = kind;
    a.field.index = index;
    post(&a);
}

static size_t day_cards(const wp_screen *s)
{
    size_t n = 0;
    for (int p = 0; p < WP_PART_COUNT; p++) {
        n += s->days[0].parts[p].card_count;
    }
    return n;
}

/* True when the step typed something and waits for the screen after it. */
static bool smoke_seed(const wp_screen *s)
{
    unsigned bit = 1u << g.smoke_step;
    if (g.smoke_seeded & bit) {
        return false;
    }
    g.smoke_seeded |= bit;
    if (g.smoke_step == 0 && s->view == WP_VIEW_DAY && day_cards(s) == 0) {
        smoke_type(WP_FIELD_CREATE_TASK, WP_PART_MORNING, "Write the weekly plan");
        smoke_type(WP_FIELD_CREATE_TASK, WP_PART_MORNING, "Answer the letters");
        smoke_type(WP_FIELD_CREATE_TASK, WP_PART_AFTERNOON, "Call the bank");
        smoke_type(WP_FIELD_CREATE_TASK, WP_PART_EVENING, "Read");
    } else if (g.smoke_step == 1 && s->task != NULL && s->step_count == 0) {
        smoke_type(WP_FIELD_LENGTH, 0, "45");
        smoke_type(WP_FIELD_CREATE_STEP, 0, "Look at last week");
        smoke_type(WP_FIELD_CREATE_STEP, 0, "List what is due");
    } else if (g.smoke_step == 3 && s->view == WP_VIEW_TODO && s->group_count == 0) {
        smoke_type(WP_FIELD_CREATE_TODO, 0, "Renew the passport");
        smoke_type(WP_FIELD_CREATE_TODO, 3, "Book the dentist");
    } else {
        return false;
    }
    g.smoke_wait = g.last_sent;
    return true;
}

static void smoke(void)
{
    if (g.snap == NULL || g.snap->seq < g.smoke_wait) {
        return;
    }
    if (smoke_seed(&g.snap->screen)) {
        return;
    }
    static const wchar_t *const names[] = {L"day",      L"task",     L"panel",      L"todo",
                                           L"settings", L"day-dark", L"three-dark", L"agenda"};
    int n = (int)(sizeof names / sizeof names[0]);
    if (g.smoke_step >= n) {
        return;
    }
    wchar_t path[MAX_PATH];
    swprintf(path, MAX_PATH, L"%ls\\%02d-%ls.png", g.smoke_dir, g.smoke_step + 1,
             names[g.smoke_step]);
    wpw_measure m = wpw_render_measure(g.render);
    g.st.dark = g.smoke_step == 5 || g.smoke_step == 6;
    g.st.days_view = g.smoke_step == 6   ? WPW_DAYS_THREE
                     : g.smoke_step == 7 ? WPW_DAYS_AGENDA
                                         : WPW_DAYS_ONE;
    wpw_layout_build(&g.layout, &g.snap->screen, &g.st, 1280, 900, &m);
    if (g.layout.failed || !wpw_render_png(g.render, &g.layout, 1280, 900, 1.0f, g.st.dark, path)) {
        say(L"smoke: could not draw %ls\n", path);
        g.exit_code = 4;
        DestroyWindow(g.hwnd);
        return;
    }
    say(L"smoke: wrote %ls\n", path);
    g.smoke_step++;
    const wp_screen *s = &g.snap->screen;
    wpw_action a;
    memset(&a, 0, sizeof a);
    switch (g.smoke_step) {
    case 1: { /* open the first task that has steps, else the first card */
        a.kind = WPW_ACT_OPEN_TASK;
        const wp_part *parts = s->days[0].parts;
        for (int p = WP_PART_COUNT - 1; p >= 0; p--) {
            if (parts[p].card_count > 0) {
                a.id = parts[p].cards[0].task;
            }
        }
        for (int p = 0; p < WP_PART_COUNT; p++) {
            for (size_t i = 0; i < parts[p].card_count; i++) {
                const wp_text *t = parts[p].cards[i].texts;
                for (size_t k = 0; k < parts[p].cards[i].text_count; k++) {
                    if (strchr(t[k].text, '/') != NULL) {
                        a.id = parts[p].cards[i].task;
                    }
                }
            }
        }
        break;
    }
    case 2:
        a.kind = WPW_ACT_OPEN_PANEL;
        a.day = s->days[0].day;
        break;
    case 3:
        a.kind = WPW_ACT_SHOW_VIEW;
        a.n = WP_VIEW_TODO;
        break;
    case 4:
        a.kind = WPW_ACT_SHOW_VIEW;
        a.n = WP_VIEW_SETTINGS;
        break;
    case 5:
        a.kind = WPW_ACT_SHOW_VIEW;
        a.n = WP_VIEW_DAY;
        break;
    case 6: /* 3 days, then Agenda's two weeks */
        a.kind = WPW_ACT_SET_DAY_COUNT;
        a.n = WPW_THREE_DAYS;
        break;
    case 7:
        a.kind = WPW_ACT_SET_DAY_COUNT;
        a.n = WPW_AGENDA_DAYS;
        break;
    default:
        g.exit_code = 0;
        DestroyWindow(g.hwnd);
        return;
    }
    post(&a);
    g.smoke_wait = g.last_sent;
}

/* ---- Window -------------------------------------------------------------- */

/* The theme (Davy, 2026-12-09): light unless the user chose dark with the
   theme button; the choice is the shell's own, kept in the registry. */
#define THEME_KEY L"Software\\Waypoint"

static bool dark_theme(void)
{
    if (g.smoke_dir != NULL) {
        return g.st.dark; /* the smoke test sets it per screen */
    }
    DWORD dark = 0, size = sizeof dark;
    RegGetValueW(HKEY_CURRENT_USER, THEME_KEY, L"Dark", RRF_RT_REG_DWORD, NULL, &dark, &size);
    return dark != 0;
}

static COLORREF theme_colour(wpw_colour k)
{
    uint32_t c = WPW_THEME[g.st.dark ? 1 : 0][k];
    return RGB((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF);
}

static void apply_theme(void)
{
    g.st.dark = dark_theme();
    BOOL dark = g.st.dark;
    /* DWMWA_USE_IMMERSIVE_DARK_MODE (20), and on Windows 11 the title
       bar, its text and the window's edge in the app's own colours
       (DWMWA_BORDER_COLOR 34, DWMWA_CAPTION_COLOR 35, DWMWA_TEXT_COLOR
       36), so the frame matches the app. */
    DwmSetWindowAttribute(g.hwnd, 20, &dark, sizeof dark);
    COLORREF bg = theme_colour(WPW_C_BG), text = theme_colour(WPW_C_MUTED);
    DwmSetWindowAttribute(g.hwnd, 34, &bg, sizeof bg);
    DwmSetWindowAttribute(g.hwnd, 35, &bg, sizeof bg);
    DwmSetWindowAttribute(g.hwnd, 36, &text, sizeof text);
    if (g.edit_brush != NULL) {
        DeleteObject(g.edit_brush);
    }
    g.edit_brush = CreateSolidBrush(theme_colour(g.edit_bg));
    /* What Windows fills a newly uncovered strip with during a resize,
       before the app has drawn it: the app's own background, so the edge
       of a growing window never flashes white or black. */
    HBRUSH old = g.bg_brush;
    g.bg_brush = CreateSolidBrush(theme_colour(WPW_C_BG));
    SetClassLongPtrW(g.hwnd, GCLP_HBRBACKGROUND, (LONG_PTR)g.bg_brush);
    if (old != NULL) {
        DeleteObject(old);
    }
}

static void toggle_theme(void)
{
    DWORD dark = g.st.dark ? 0 : 1;
    if (g.smoke_dir == NULL) {
        RegSetKeyValueW(HKEY_CURRENT_USER, THEME_KEY, L"Dark", REG_DWORD, &dark, sizeof dark);
    } else {
        g.st.dark = dark != 0;
    }
    apply_theme();
    relayout();
    InvalidateRect(g.hwnd, NULL, TRUE);
    if (g.edit != NULL) {
        InvalidateRect(g.edit, NULL, TRUE);
    }
}

/* The sidebar and the view switch: the shell's own choices (the core
   gives the days), kept in the registry beside the theme. */
static DWORD pref(const wchar_t *name, DWORD fallback)
{
    DWORD v = fallback, size = sizeof v;
    if (g.smoke_dir == NULL && RegGetValueW(HKEY_CURRENT_USER, THEME_KEY, name, RRF_RT_REG_DWORD,
                                            NULL, &v, &size) != ERROR_SUCCESS) {
        v = fallback;
    }
    return v;
}

static void set_pref(const wchar_t *name, DWORD v)
{
    if (g.smoke_dir == NULL) {
        RegSetKeyValueW(HKEY_CURRENT_USER, THEME_KEY, name, REG_DWORD, &v, sizeof v);
    }
}

static void load_prefs(void)
{
    g.st.sidebar = pref(L"Sidebar", 1) != 0;
    DWORD v = pref(L"DaysView", WPW_DAYS_ONE);
    g.st.days_view = v < (DWORD)WPW_DAYS_COUNT ? (int)v : WPW_DAYS_ONE;
    g.st.todo_folded = pref(L"TodoFolded", WPW_TODO_FOLDED_AT_START) & 0x1f;
}

static void toggle_sidebar(void)
{
    wpw_fit_want want = {
        .w = g.width, .h = g.height, .sidebar = g.st.sidebar, .drawer = g.st.drawer, .days = 1};
    want.pane = g.layout.pane.w > 0;
    wpw_fit_toggle_sidebar(&want);
    g.st.sidebar = want.sidebar;
    g.st.drawer = want.drawer;
    set_pref(L"Sidebar", g.st.sidebar ? 1 : 0);
    relayout();
    place_edit();
    InvalidateRect(g.hwnd, NULL, FALSE);
}

/* 1.15: the computer's name (its DNS host name) in WTF-8, or "" when the
   system gives none; the core thread gives it to the core after wp_open. */
static void device_name(char *out, size_t cap)
{
    out[0] = '\0';
    WCHAR name[128];
    DWORD n = (DWORD)(sizeof name / sizeof name[0]);
    if (!GetComputerNameExW(ComputerNamePhysicalDnsHostname, name, &n) || n == 0 ||
        (size_t)n * 3 >= cap) {
        return;
    }
    size_t len = wpw_wtf8_from_utf16((const uint16_t *)name, (size_t)n, out);
    out[len] = '\0';
}

/* The core shows 1 day for Day, 3 for 3 days, 14 for Agenda
   (wpw_days_view_count, wp_set_day_count; the shell keeps the choice and
   sets it after wp_open). */
static void post_day_count(void)
{
    wpw_action a;
    memset(&a, 0, sizeof a);
    a.kind = WPW_ACT_SET_DAY_COUNT;
    a.n = wpw_days_view_count(g.st.days_view);
    post(&a);
}

static void set_days_view(int view)
{
    if (view < 0 || view >= WPW_DAYS_COUNT || view == g.st.days_view) {
        return;
    }
    bool count = wpw_days_view_count(view) != wpw_days_view_count(g.st.days_view);
    g.st.days_view = view;
    if (count) {
        post_day_count();
    }
    g.st.scroll = 0;
    set_pref(L"DaysView", (DWORD)view);
    relayout();
    place_edit();
    InvalidateRect(g.hwnd, NULL, FALSE);
}

static void resized(void)
{
    RECT rc;
    GetClientRect(g.hwnd, &rc);
    g.width = (float)(rc.right - rc.left) * 96.0f / g.dpi;
    g.height = (float)(rc.bottom - rc.top) * 96.0f / g.dpi;
    wpw_render_resize(g.render, (UINT)(rc.right - rc.left), (UINT)(rc.bottom - rc.top));
    relayout();
    place_edit();
}

/* The smallest window: in pixels at the window's DPI. */
/* The smallest window: a client area of WPW_MIN_CLIENT_W x _H DIPs
   (fit.h) plus the frame at the window's DPI. */
typedef BOOL(WINAPI *adjust_for_dpi)(LPRECT, DWORD, BOOL, DWORD, UINT);

static void min_track(POINT *p)
{
    RECT r = {0, 0, px(WPW_MIN_CLIENT_W), px(WPW_MIN_CLIENT_H)};
    DWORD style = (DWORD)GetWindowLongW(g.hwnd, GWL_STYLE);
    DWORD ex = (DWORD)GetWindowLongW(g.hwnd, GWL_EXSTYLE);
    FARPROC proc = GetProcAddress(GetModuleHandleW(L"user32.dll"), "AdjustWindowRectExForDpi");
    adjust_for_dpi adjust = (adjust_for_dpi)(void (*)(void))proc;
    if (adjust == NULL || !adjust(&r, style, FALSE, ex, (UINT)(g.dpi + 0.5f))) {
        AdjustWindowRectEx(&r, style, FALSE, ex); /* before Windows 10 1607 */
    }
    p->x = r.right - r.left;
    p->y = r.bottom - r.top;
}

/* Only once the window was shown: --smoke and an exit before the first
   screen keep the saved place. */
static void save_placement(void)
{
    if (g.shown && g.placement_path[0] != L'\0') {
        wpw_placement_save(g.hwnd, g.placement_path);
    }
}

static void wake_ui(void *ctx)
{
    /* Core thread: only a message to the UI's loop (ARCH-3 item 4). */
    PostMessageW((HWND)ctx, WM_APP_SCREEN, 0, 0);
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (g.hwnd == NULL) {
        g.hwnd = hwnd; /* messages come before CreateWindowExW returns */
    }
    switch (msg) {
    case WM_APP_RELAYOUT:
        relayout();
        place_edit();
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    case WM_APP_SCREEN:
        take_screen();
        if (g.smoke_dir != NULL) {
            smoke();
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        if (!wpw_render_window(g.render, hwnd, &g.layout, g.dpi, g.st.dark)) {
            InvalidateRect(hwnd, NULL, FALSE);
        } else if (g.snap != NULL) {
            /* The first frame with a screen of the core (docs/PERF.md). */
            wchar_t line[256];
            if (wpw_startup_mark(WPW_START_FRAME, g.private_dir, g.release, line, 256) &&
                g.smoke_dir != NULL) {
                say(L"smoke: start %ls", line);
            }
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        if (wp == SIZE_MINIMIZED) {
            return 0; /* a client area of 0 x 0: nothing to lay out */
        }
        /* Maximize and restore send no WM_EXITSIZEMOVE; a drag sends many
           WM_SIZE, so only a change of the maximized state saves. */
        if ((wp == SIZE_MAXIMIZED) != g.maximized) {
            g.maximized = wp == SIZE_MAXIMIZED;
            save_placement();
        }
        resized();
        /* Draw now, not when the queue empties: during a live resize the
           frame and the content then move together.  The whole window,
           because the layout moved, also when it shrank. */
        RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOERASE);
        return 0;
    case WM_DPICHANGED: {
        g.dpi = (float)HIWORD(wp);
        const RECT *r = (const RECT *)lp;
        make_edit_font();
        SetWindowPos(hwnd, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        resized();
        return 0;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mm = (MINMAXINFO *)lp;
        min_track(&mm->ptMinTrackSize);
        return 0;
    }
    case WM_EXITSIZEMOVE:
        save_placement();
        return 0;
    case WM_ENDSESSION:
        if (wp) {
            save_placement(); /* sign-out: no WM_CLOSE comes */
        }
        return 0;
    case WPW_MSG_TEST_PASSES:
        return (LRESULT)g.watch_passes;
    case WM_LBUTTONDOWN:
        press(dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp)));
        return 0;
    case WM_MOUSEMOVE:
        if (g.st.drag.phase != WPW_DRAG_NONE && (wp & MK_LBUTTON)) {
            drag_to(dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp)));
        } else {
            hover_to(dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp)));
        }
        return 0;
    case WM_MOUSELEAVE:
        g.tracking_leave = false;
        hover_to(-1, -1);
        return 0;
    case WM_LBUTTONUP:
        if (g.st.drag.phase != WPW_DRAG_NONE) {
            drag_to(dip(GET_X_LPARAM(lp)), dip(GET_Y_LPARAM(lp)));
            release();
        }
        return 0;
    case WM_CAPTURECHANGED:
        if ((HWND)lp != hwnd && g.st.drag.phase != WPW_DRAG_NONE) {
            drag_stop();
        }
        return 0;
    case WM_CANCELMODE:
        if (g.st.drag.phase != WPW_DRAG_NONE) {
            drag_stop();
        }
        break;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE && g.st.drag.phase != WPW_DRAG_NONE) {
            drag_stop();
            return 0;
        }
        if (wp == VK_ESCAPE && g.st.menu != WPW_MENU_NONE) {
            g.st.menu = WPW_MENU_NONE;
            relayout_paint();
            return 0;
        }
        if (wp == VK_ESCAPE && g.snap != NULL && g.snap->screen.add != NULL) {
            wpw_action a; /* 3.12: Esc is the add sheet's Cancel */
            memset(&a, 0, sizeof a);
            a.kind = WPW_ACT_ADD_CANCEL;
            post(&a);
            return 0;
        }
        break;
    case WM_MOUSEWHEEL: {
        POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd, &p);
        float x = (float)p.x * 96.0f / g.dpi;
        float d = -(float)GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA * 60.0f;
        if (g.layout.pane.w > 0 && x >= g.layout.pane.x) {
            g.st.pane_scroll += d;
        } else if (g.layout.sidebar.w > 0 && x < g.layout.sidebar.x + g.layout.sidebar.w) {
            g.st.side_scroll += d;
        } else {
            g.st.scroll += d;
        }
        relayout();
        place_edit();
        if (g.st.drag.phase == WPW_DRAG_DRAGGING) {
            drag_cursor();
        }
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && g.st.drag.phase == WPW_DRAG_DRAGGING) {
            drag_cursor();
            return TRUE;
        }
        if (LOWORD(lp) == HTCLIENT) {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(hwnd, &p);
            const wpw_hit *h =
                wpw_layout_hit(&g.layout, (float)p.x * 96.0f / g.dpi, (float)p.y * 96.0f / g.dpi);
            LPCWSTR c = IDC_ARROW;
            if (h != NULL) {
                c = h->kind == WPW_HIT_FIELD || h->kind == WPW_HIT_START ? IDC_IBEAM : IDC_HAND;
            } else {
                /* A step's grip (drag.h): nothing to click, something to move. */
                wpw_drag probe;
                if (wpw_drag_press(&probe, &g.layout, (float)p.x * 96.0f / g.dpi,
                                   (float)p.y * 96.0f / g.dpi)) {
                    c = IDC_SIZEALL;
                }
            }
            SetCursor(LoadCursorW(NULL, c));
            return TRUE;
        }
        break;
    case WM_COMMAND:
        if (LOWORD(wp) == EDIT_ID && HIWORD(wp) == EN_CHANGE) {
            edit_changed();
            return 0;
        }
        break;
    case WM_CTLCOLOREDIT: {
        HDC dc = (HDC)wp;
        uint32_t t = WPW_THEME[g.st.dark ? 1 : 0][WPW_C_TEXT];
        uint32_t b = WPW_THEME[g.st.dark ? 1 : 0][g.edit_bg];
        SetTextColor(dc, RGB((t >> 16) & 0xFF, (t >> 8) & 0xFF, t & 0xFF));
        SetBkColor(dc, RGB((b >> 16) & 0xFF, (b >> 8) & 0xFF, b & 0xFF));
        return (LRESULT)g.edit_brush;
    }
    case WM_TIMECHANGE:
        post_kind(WPW_ACT_TIME_PASSED); /* the clock was set (waypoint.h, wp_time_passed) */
        return 0;
    case WM_SETTINGCHANGE:
        if (lp != 0 && wcscmp((const wchar_t *)lp, L"intl") == 0) {
            post_kind(WPW_ACT_TIME_PASSED); /* perhaps the time zone */
        }
        return 0;
    case WM_TIMER:
        if (wp == DRAG_TIMER) {
            drag_scroll();
            return 0;
        }
        if (wp == WATCH_TIMER) {
            KillTimer(hwnd, WATCH_TIMER);
            g.watch_passes++;
            post_kind(WPW_ACT_FOLDER_CHANGED); /* 1.8: a file in the folder changed */
            return 0;
        }
        if (wp == UPDATE_TIMER) {
            SetTimer(hwnd, UPDATE_TIMER, UPDATE_EVERY_MS, NULL);
            if (g.update_check == NULL) {
                g.update_check = wpw_update_spawn(g.update_dir, g.release);
            }
            return 0;
        }
        if (wp == SMOKE_TIMER) {
            say(L"smoke: timed out at step %d\n", g.smoke_step);
            g.exit_code = 2;
            DestroyWindow(hwnd);
        }
        return 0;
    case WPW_MSG_TEST_RESTART:
        g.restart = true; /* the end of wWinMain puts the new build in */
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
        return 0;
    case WM_CLOSE:
        save_placement();
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(g.exit_code);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ---- Start and end -------------------------------------------------------- */

/* This build's release tag into g.release: WPW_RELEASE, or under --data
   the test hook "--as TAG" anywhere on the line.  False on a --as that is
   not a valid tag. */
static bool release_tag(wchar_t **argv, int argc)
{
    snprintf(g.release, sizeof g.release, "%s", WPW_RELEASE);
    bool test = false;
    for (int i = 1; argv != NULL && i < argc; i++) {
        test = test || wcscmp(argv[i], L"--data") == 0 || wcscmp(argv[i], L"--update-fetch") == 0;
    }
    for (int i = 1; test && i + 1 < argc; i++) {
        if (wcscmp(argv[i], L"--as") != 0) {
            continue;
        }
        size_t len = wcslen(argv[i + 1]);
        if (len >= sizeof g.release) {
            return false;
        }
        for (size_t k = 0; k <= len; k++) {
            g.release[k] = argv[i + 1][k] < 128 ? (char)argv[i + 1][k] : '?';
        }
        return wpw_update_tag_valid(g.release);
    }
    return true;
}

/* The update check ended: a newer build is ready to go in. */
static void update_checked(void)
{
    DWORD code = 0;
    GetExitCodeProcess(g.update_check, &code);
    CloseHandle(g.update_check);
    g.update_check = NULL;
    if (code == WPW_UPDATE_EXIT_READY && !g.st.update_ready) {
        g.st.update_ready = true;
        relayout_paint();
    }
}

/* Starts `exe` as this process was started: under --data with that, so
   a test's run stays in its folder. */
static void relaunch(const wchar_t *exe)
{
    wchar_t args[MAX_PATH + 16] = L"";
    if (g.data_root != NULL && g.smoke_dir == NULL) {
        swprintf(args, sizeof args / sizeof args[0], L"--data \"%ls\"", g.data_root);
    }
    wpw_update_launch(exe, args);
}

static const void *resource(int id, size_t *size)
{
    HRSRC r = FindResourceW(NULL, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
    HGLOBAL h = r != NULL ? LoadResource(NULL, r) : NULL;
    *size = r != NULL ? SizeofResource(NULL, r) : 0;
    return h != NULL ? LockResource(h) : NULL;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmd, int show)
{
    (void)prev;
    (void)cmd;
    wpw_startup_mark(WPW_START_MAIN, NULL, NULL, NULL, 0);
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv != NULL && argc == 2 && wcscmp(argv[1], L"--probe") == 0) {
        LocalFree(argv);
        return WPW_PROBE_EXIT;
    }
    if (!release_tag(argv, argc)) {
        LocalFree(argv);
        return WPW_UPDATE_EXIT_FAILED;
    }
    if (argv != NULL && argc == 5 && wcscmp(argv[1], L"--update-fetch") == 0) {
        int code = wpw_update_fetch(argv[2], g.release);
        LocalFree(argv);
        return code;
    }
    SetCurrentProcessExplicitAppUserModelID(WPW_AUMID);
    if (argv != NULL && argc >= 2 &&
        (wcscmp(argv[1], L"--install") == 0 || wcscmp(argv[1], L"--uninstall") == 0)) {
        const wchar_t *root = argc >= 4 && wcscmp(argv[2], L"--install-root") == 0 ? argv[3] : NULL;
        CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
        int code = wcscmp(argv[1], L"--install") == 0 ? wpw_install(root) : wpw_uninstall(root);
        CoUninitialize();
        LocalFree(argv);
        return code;
    }
    wpw_install_cleanup();
    if (argv != NULL && argc >= 3 && wcscmp(argv[1], L"--data") == 0) {
        g.data_root = argv[2];
    }
    if (argv != NULL && argc >= 3 && wcscmp(argv[1], L"--smoke") == 0) {
        g.smoke_dir = argv[2];
        g.data_root = argv[2];
        wchar_t log[MAX_PATH];
        swprintf(log, MAX_PATH, L"%ls\\smoke.log", g.smoke_dir);
        smoke_log = _wfopen(log, L"w");
        AddVectoredExceptionHandler(1, smoke_crash);
        /* The smoke test reports on the console it was started from. */
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            freopen("CONOUT$", "w", stdout);
            freopen("CONOUT$", "w", stderr);
        }
    }
    /* One process per install (1.13): a second launch brings the first
       one's window forward and ends here, before it shows anything. */
    wchar_t private_dir[MAX_PATH];
    uint64_t key = 0;
    HANDLE instance_mutex = NULL;
    if (wpw_private_dir(g.data_root, private_dir, MAX_PATH)) {
        key = wpw_instance_key(private_dir);
        wcscpy_s(g.private_dir, MAX_PATH, private_dir);
        if (!wpw_instance_first(key, &instance_mutex)) {
            LocalFree(argv);
            return 0;
        }
        swprintf(g.placement_path, sizeof g.placement_path / sizeof g.placement_path[0],
                 L"%ls\\window", private_dir);
        swprintf(g.update_dir, sizeof g.update_dir / sizeof g.update_dir[0], L"%ls\\update",
                 private_dir);
    }
    /* A newer build downloaded earlier goes in before anything opens:
       this process ends and the new exe starts in its place. */
    bool updates = g.smoke_dir == NULL && g.update_dir[0] != L'\0' && g.release[0] != '\0';
    wchar_t new_exe[1024];
    if (updates && wpw_update_apply(g.update_dir, g.release, new_exe)) {
        if (instance_mutex != NULL) {
            CloseHandle(instance_mutex);
        }
        relaunch(new_exe);
        LocalFree(argv);
        return 0;
    }
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    /* Fonts: for Direct2D from memory, for the edit control through GDI. */
    const void *fonts[2];
    size_t sizes[2];
    size_t count = 0;
    int ids[2] = {IDR_FONT_FIGTREE, IDR_FONT_FRAUNCES};
    for (int i = 0; i < 2; i++) {
        fonts[count] = resource(ids[i], &sizes[count]);
        if (fonts[count] != NULL) {
            DWORD installed = 0;
            AddFontMemResourceEx((void *)fonts[count], (DWORD)sizes[count], NULL, &installed);
            count++;
        }
    }
    g.render = wpw_render_new(fonts, sizes, count);
    if (g.render == NULL) {
        return fail(L"Direct2D or DirectWrite is not available.");
    }

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = window_proc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(IDI_WAYPOINT));
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = CLASS_NAME;
    if (RegisterClassExW(&wc) == 0) {
        return fail(L"Cannot register the window class.");
    }

    g.dpi = 96.0f;
    HDC screen = GetDC(NULL);
    if (screen != NULL) {
        g.dpi = (float)GetDeviceCaps(screen, LOGPIXELSX);
        ReleaseDC(NULL, screen);
    }
    g.hwnd =
        CreateWindowExW(0, CLASS_NAME, L"Waypoint", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                        CW_USEDEFAULT, CW_USEDEFAULT, px(1280), px(900), NULL, NULL, inst, NULL);
    if (g.hwnd == NULL) {
        return fail(L"Cannot create the window.");
    }
    FARPROC proc = GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
    dpi_for_window dpi_for = (dpi_for_window)(void (*)(void))proc;
    if (dpi_for != NULL && dpi_for(g.hwnd) != 0) {
        g.dpi = (float)dpi_for(g.hwnd);
        SetWindowPos(g.hwnd, NULL, 0, 0, px(1280), px(900), SWP_NOMOVE | SWP_NOZORDER);
    }
    wpw_instance_mark(g.hwnd, key);
    /* The place of the last run (1.2), on the still hidden window. */
    g.show_cmd = show;
    if (g.smoke_dir == NULL) {
        POINT min;
        min_track(&min);
        int saved = SW_SHOWNORMAL;
        if (wpw_placement_load(g.hwnd, g.placement_path, min.x, min.y, &saved)) {
            g.show_cmd =
                show == SW_SHOWMINIMIZED || show == SW_SHOWMINNOACTIVE || show == SW_MINIMIZE
                    ? show
                    : saved;
            g.maximized = saved == SW_SHOWMAXIMIZED;
        }
    }
    g.edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, g.hwnd,
                             (HMENU)(INT_PTR)EDIT_ID, inst, NULL);
    g.edit_proc = (WNDPROC)SetWindowLongPtrW(g.edit, GWLP_WNDPROC, (LONG_PTR)edit_proc);
    make_edit_font();
    load_prefs();
    g.hover_band = -1;
    apply_theme();
    wpw_layout_init(&g.layout);
    resized();

    /* The core thread (CONV-12). */
    g.bridge = wpw_bridge_new(wake_ui, g.hwnd);
    g.host = g.bridge != NULL ? wpw_host_win_init(&g.core.host, g.data_root) : NULL;
    if (g.host == NULL) {
        return fail(L"Cannot open local data");
    }
    g.core.bridge = g.bridge;
    g.core.ms_to_next_date = wpw_host_win_ms_to_next_date;
    g.core.watch_folder = wpw_host_win_watch_folder;
    g.core.write_file = wpw_host_win_write_file;
    device_name(g.core.device_name, sizeof g.core.device_name);
    g.core.ctx = g.host;
    g.core_running = wpw_core_thread_start(&g.core);
    if (!g.core_running) {
        return fail(L"Cannot start the core thread.");
    }
    if (g.st.days_view != WPW_DAYS_ONE) {
        post_day_count(); /* the core starts with one day */
    }
    if (g.smoke_dir != NULL) {
        wchar_t families[512];
        wpw_render_fonts(g.render, families, 512);
        say(L"smoke: started, %u fonts bundled (%ls), dpi %d\n", (unsigned)count, families,
            (int)g.dpi);
        SetTimer(g.hwnd, SMOKE_TIMER, 60000, NULL);
    }
    /* The update check starts at once, in its own process, so nothing
       waits for it (Davy, 2026-12-11); then daily.  Not under --data: a
       test's run stays off the network. */
    if (updates && g.data_root == NULL) {
        g.update_check = wpw_update_spawn(g.update_dir, g.release);
        SetTimer(g.hwnd, UPDATE_TIMER, UPDATE_EVERY_MS, NULL);
    }
    /* Not shown yet: the first screen shows the window (take_screen). */

    /* The event loop, which also waits for changes in the folder (1.8)
       and for the update check to end (WIN-5: two handles at most).  A
       change (re)starts a short timer, so a burst (a sync tool's temp
       file, then its rename) is one read pass. */
    for (bool running = true; running;) {
        HANDLE hs[2];
        DWORD n = 0;
        int watch = -1, check = -1;
        if (g.watch.handle != NULL) {
            watch = (int)n;
            hs[n++] = g.watch.handle;
        }
        if (g.update_check != NULL) {
            check = (int)n;
            hs[n++] = g.update_check;
        }
        DWORD r = MsgWaitForMultipleObjectsEx(n, hs, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (watch >= 0 && r == WAIT_OBJECT_0 + (DWORD)watch) {
            wpw_watch_next(&g.watch);
            if (IsWindow(g.hwnd)) {
                SetTimer(g.hwnd, WATCH_TIMER, WATCH_QUIET_MS, NULL);
            }
            continue;
        }
        if (check >= 0 && r == WAIT_OBJECT_0 + (DWORD)check) {
            update_checked();
            continue;
        }
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    /* The window is gone: the core closes (7.4, 0.7) on its thread. */
    post_kind(WPW_ACT_QUIT);
    wpw_core_thread_join(&g.core);
    wpw_snapshot_free(g.snap);
    wpw_bridge_free(g.bridge);
    wpw_host_win_free(g.host);
    wpw_layout_free(&g.layout);
    wpw_render_free(g.render);
    free(g.edit_text);
    if (g.edit_font != NULL) {
        DeleteObject(g.edit_font);
    }
    if (g.edit_brush != NULL) {
        DeleteObject(g.edit_brush);
    }
    if (g.bg_brush != NULL) {
        DeleteObject(g.bg_brush);
    }
    if (smoke_log != NULL) {
        say(L"smoke: exit %d\n", g.exit_code);
        fclose(smoke_log);
    }
    wpw_watch_free(&g.watch);
    if (g.update_check != NULL) {
        CloseHandle(g.update_check); /* it ends on its own */
    }
    if (instance_mutex != NULL) {
        CloseHandle(instance_mutex);
    }
    /* Restart: the core is closed and this process holds nothing; the
       newer build goes in (or, when that fails, this one starts again). */
    if (g.restart) {
        wchar_t self[1024];
        bool updated = updates && wpw_update_apply(g.update_dir, g.release, self);
        DWORD n = updated ? 1 : GetModuleFileNameW(NULL, self, 1024);
        if (n > 0 && n < 1024) {
            relaunch(self);
        }
    }
    LocalFree(argv);
    CoUninitialize();
    return g.exit_code;
}
