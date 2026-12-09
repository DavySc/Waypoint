// Direct2D and DirectWrite glue (render.h).  C++ only because the SDK's
// headers are; written as C would be: no exceptions, no RTTI, no STL.
#include "render.h"

#include "icons.h"
#include "tokens.h"

#include <d2d1.h>
#include <dwrite_3.h>
#include <wincodec.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

template <class T> static void release(T *&p)
{
    if (p != NULL) {
        p->Release();
        p = NULL;
    }
}

enum { ICON_CACHE = 32, MEASURE_CACHE = 4096 };

// A measured text, remembered: a live resize lays the window out again at
// every step, and most texts measure the same at every width (CreateText-
// Layout is the layout's whole cost).  Keyed by a 64-bit hash of the font,
// the kind and the text, and the wrap width for a height; a slot is simply
// overwritten when another text lands on it.
struct measured {
    uint64_t key; // 0: empty
    float width;  // the wrap width of a height; -1 for a one-line width
    float value;
};

struct wpw_render {
    ID2D1Factory *d2d;
    IDWriteFactory *dw;
    IWICImagingFactory *wic;
    IDWriteFontCollection *fonts; // bundled fonts, or NULL: the system's
    IDWriteTextFormat *formats[WPW_F_COUNT];
    ID2D1StrokeStyle *round;
    ID2D1StrokeStyle *dash;
    ID2D1HwndRenderTarget *target;
    HWND hwnd;
    struct {
        const char *name;
        ID2D1PathGeometry *geometry;
    } icons[ICON_CACHE];
    size_t icon_count;
    measured measures[MEASURE_CACHE];
};

// ---- Text ------------------------------------------------------------------

// UTF-8 to UTF-16, into `buf` when it fits, else into a new block that the
// caller frees (*heap).  NULL on failure.
static wchar_t *utf16(const char *s, wchar_t *buf, int cap, int *len, bool *heap, bool upper)
{
    *heap = false;
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) {
        return NULL;
    }
    wchar_t *w = buf;
    if (n > cap) {
        w = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
        if (w == NULL) {
            return NULL;
        }
        *heap = true;
    }
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    if (upper) {
        for (int i = 0; i < n; i++) {
            if (w[i] >= L'a' && w[i] <= L'z') {
                w[i] = (wchar_t)(w[i] - 32);
            }
        }
    }
    *len = n - 1;
    return w;
}

static IDWriteTextLayout *make_layout(wpw_render *r, wpw_font f, const char *text, float w, float h,
                                      unsigned flags)
{
    wchar_t buf[256];
    int len = 0;
    bool heap = false;
    wchar_t *t = utf16(text, buf, 256, &len, &heap, (flags & WPW_TEXT_UPPER) != 0);
    if (t == NULL) {
        return NULL;
    }
    IDWriteTextLayout *layout = NULL;
    HRESULT hr = r->dw->CreateTextLayout(t, (UINT32)len, r->formats[f], w > 0 ? w : 1,
                                         h > 0 ? h : 1, &layout);
    if (heap) {
        free(t);
    }
    if (FAILED(hr)) {
        return NULL;
    }
    DWRITE_TEXT_RANGE all = {0, (UINT32)len};
    if (flags & WPW_TEXT_WRAP) {
        layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    } else {
        layout->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        IDWriteInlineObject *sign = NULL;
        if (SUCCEEDED(r->dw->CreateEllipsisTrimmingSign(r->formats[f], &sign))) {
            DWRITE_TRIMMING trim = {DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            layout->SetTrimming(&trim, sign);
            sign->Release();
        }
    }
    if (flags & WPW_TEXT_CENTER) {
        layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    } else if (flags & WPW_TEXT_RIGHT) {
        layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
    }
    if (flags & WPW_TEXT_STRIKE) {
        layout->SetStrikethrough(TRUE, all);
    }
    if (flags & WPW_TEXT_UNDERLINE) {
        layout->SetUnderline(TRUE, all);
    }
    float tracking = WPW_FONTS[f].tracking;
    if (tracking > 0) {
        IDWriteTextLayout1 *l1 = NULL;
        if (SUCCEEDED(layout->QueryInterface(__uuidof(IDWriteTextLayout1), (void **)&l1))) {
            float px = tracking * WPW_FONTS[f].size;
            l1->SetCharacterSpacing(0, px, 0, all);
            l1->Release();
        }
    }
    return layout;
}

static uint64_t measure_key(wpw_font f, const char *text, bool height)
{
    uint64_t k = 14695981039346656037ull; // FNV-1a
    for (const unsigned char *p = (const unsigned char *)text; *p != 0; p++) {
        k = (k ^ *p) * 1099511628211ull;
    }
    k = (k ^ (uint64_t)f) * 1099511628211ull;
    k = (k ^ (height ? 1u : 2u)) * 1099511628211ull;
    return k != 0 ? k : 1;
}

static measured *measure_slot(wpw_render *r, uint64_t key, float width, bool *hit)
{
    measured *m = &r->measures[(key ^ (key >> 32)) % MEASURE_CACHE];
    *hit = m->key == key && m->width == width;
    return m;
}

static float measure_height(void *ctx, wpw_font f, const char *text, float w)
{
    wpw_render *r = (wpw_render *)ctx;
    uint64_t key = measure_key(f, text, true);
    bool hit = false;
    measured *slot = measure_slot(r, key, w, &hit);
    if (hit) {
        return slot->value;
    }
    IDWriteTextLayout *l = make_layout(r, f, text, w, 100000, WPW_TEXT_WRAP);
    if (l == NULL) {
        return WPW_FONTS[f].line;
    }
    DWRITE_TEXT_METRICS m;
    bool ok = SUCCEEDED(l->GetMetrics(&m));
    l->Release();
    if (!ok) {
        return WPW_FONTS[f].line;
    }
    *slot = {key, w, m.height};
    return m.height;
}

static float measure_width(void *ctx, wpw_font f, const char *text)
{
    wpw_render *r = (wpw_render *)ctx;
    uint64_t key = measure_key(f, text, false);
    bool hit = false;
    measured *slot = measure_slot(r, key, -1, &hit);
    if (hit) {
        return slot->value;
    }
    // Headings with letter spacing are drawn in capitals: measured so too.
    unsigned upper = WPW_FONTS[f].tracking > 0 ? WPW_TEXT_UPPER : 0;
    IDWriteTextLayout *l = make_layout(r, f, text, 100000, 100, upper);
    if (l == NULL) {
        return 0;
    }
    DWRITE_TRIMMING none = {DWRITE_TRIMMING_GRANULARITY_NONE, 0, 0};
    l->SetTrimming(&none, NULL); // the struct is required (Wine reads it)
    DWRITE_TEXT_METRICS m;
    bool ok = SUCCEEDED(l->GetMetrics(&m));
    l->Release();
    if (!ok) {
        return 0;
    }
    *slot = {key, -1, m.widthIncludingTrailingWhitespace};
    return m.widthIncludingTrailingWhitespace;
}

extern "C" wpw_measure wpw_render_measure(wpw_render *r)
{
    wpw_measure m = {r, measure_height, measure_width};
    return m;
}

// ---- Fonts ------------------------------------------------------------------

// The bundled fonts as one collection (Windows 10 1803 and later); NULL
// on older systems or when a file is not a font.
static IDWriteFontCollection *bundled(IDWriteFactory *dw, const void *const *fonts,
                                      const size_t *sizes, size_t count)
{
    IDWriteFactory5 *f5 = NULL;
    if (count == 0 || FAILED(dw->QueryInterface(__uuidof(IDWriteFactory5), (void **)&f5))) {
        return NULL;
    }
    IDWriteFontCollection1 *out = NULL;
    IDWriteInMemoryFontFileLoader *loader = NULL;
    IDWriteFontSetBuilder1 *builder = NULL;
    IDWriteFontSet *set = NULL;
    bool ok = SUCCEEDED(f5->CreateInMemoryFontFileLoader(&loader)) &&
              SUCCEEDED(f5->RegisterFontFileLoader(loader)) &&
              SUCCEEDED(f5->CreateFontSetBuilder(&builder));
    for (size_t i = 0; ok && i < count; i++) {
        IDWriteFontFile *file = NULL;
        ok = SUCCEEDED(loader->CreateInMemoryFontFileReference(f5, fonts[i], (UINT32)sizes[i], NULL,
                                                               &file)) &&
             SUCCEEDED(builder->AddFontFile(file));
        release(file);
    }
    ok = ok && SUCCEEDED(builder->CreateFontSet(&set)) &&
         SUCCEEDED(f5->CreateFontCollectionFromFontSet(set, &out));
    release(set);
    release(builder);
    // The loader stays registered for the life of the process: the
    // collection's files are read through it.
    release(loader);
    release(f5);
    return ok ? out : NULL;
}

// The family of `collection` named `want`, or else the first whose name
// starts with it: DirectWrite names a variable font's families from its
// STAT table, so Fraunces can come as "Fraunces 9pt" and the like.
static bool family_name(IDWriteFontCollection *collection, const wchar_t *want, wchar_t *out,
                        size_t cap)
{
    UINT32 index = 0;
    BOOL exists = FALSE;
    if (SUCCEEDED(collection->FindFamilyName(want, &index, &exists)) && exists) {
        wcsncpy(out, want, cap - 1);
        out[cap - 1] = 0;
        return true;
    }
    size_t wl = wcslen(want);
    for (UINT32 i = 0; i < collection->GetFontFamilyCount(); i++) {
        IDWriteFontFamily *fam = NULL;
        IDWriteLocalizedStrings *names = NULL;
        bool found = false;
        if (SUCCEEDED(collection->GetFontFamily(i, &fam)) &&
            SUCCEEDED(fam->GetFamilyNames(&names)) && names->GetCount() > 0) {
            UINT32 len = 0;
            if (SUCCEEDED(names->GetStringLength(0, &len)) && len + 1 <= cap &&
                SUCCEEDED(names->GetString(0, out, (UINT32)cap)) && wcsncmp(out, want, wl) == 0) {
                found = true;
            }
        }
        release(names);
        release(fam);
        if (found) {
            return true;
        }
    }
    return false;
}

extern "C" void wpw_render_fonts(wpw_render *r, wchar_t *out, size_t cap)
{
    out[0] = 0;
    if (r->fonts == NULL) {
        wcsncpy(out, L"(system fonts)", cap - 1);
        out[cap - 1] = 0;
        return;
    }
    for (UINT32 i = 0; i < r->fonts->GetFontFamilyCount(); i++) {
        IDWriteFontFamily *fam = NULL;
        IDWriteLocalizedStrings *names = NULL;
        wchar_t name[64];
        if (SUCCEEDED(r->fonts->GetFontFamily(i, &fam)) && SUCCEEDED(fam->GetFamilyNames(&names)) &&
            names->GetCount() > 0 && SUCCEEDED(names->GetString(0, name, 64)) &&
            wcslen(out) + wcslen(name) + 3 < cap) {
            wcscat(out, name);
            wcscat(out, L"; ");
        }
        release(names);
        release(fam);
    }
}

static bool make_formats(wpw_render *r)
{
    for (int i = 0; i < WPW_F_COUNT; i++) {
        const wpw_font_spec *s = &WPW_FONTS[i];
        wchar_t family[64];
        MultiByteToWideChar(CP_UTF8, 0, s->family, -1, family, 64);
        IDWriteFontCollection *collection = r->fonts;
        if (collection != NULL) {
            wchar_t found[64];
            if (!family_name(collection, family, found, 64)) {
                return false; // the caller falls back to the system's fonts
            }
            wcscpy(family, found);
        } else {
            // The system's: Segoe UI for Figtree, Georgia for Fraunces
            // (the canvas's own fallback, Desktop.dc.html).
            wcscpy(family, strcmp(s->family, "Fraunces") == 0 ? L"Georgia" : L"Segoe UI");
        }
        HRESULT hr = r->dw->CreateTextFormat(family, collection, (DWRITE_FONT_WEIGHT)s->weight,
                                             DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                             s->size, L"en-gb", &r->formats[i]);
        if (FAILED(hr)) {
            return false;
        }
        r->formats[i]->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, s->line, s->line * 0.78f);
    }
    return true;
}

extern "C" wpw_render *wpw_render_new(const void *const *fonts, const size_t *sizes, size_t count)
{
    wpw_render *r = (wpw_render *)calloc(1, sizeof *r);
    if (r == NULL) {
        return NULL;
    }
    D2D1_FACTORY_OPTIONS opts = {D2D1_DEBUG_LEVEL_NONE};
    bool ok = SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory),
                                          &opts, (void **)&r->d2d)) &&
              SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                            (IUnknown **)&r->dw));
    if (ok) {
        r->fonts = bundled(r->dw, fonts, sizes, count);
        ok = make_formats(r);
        if (!ok && r->fonts != NULL) {
            // The bundled fonts load but a format cannot use them.
            for (int i = 0; i < WPW_F_COUNT; i++) {
                release(r->formats[i]);
            }
            release(r->fonts);
            ok = make_formats(r);
        }
    }
    D2D1_STROKE_STYLE_PROPERTIES round = {D2D1_CAP_STYLE_ROUND,
                                          D2D1_CAP_STYLE_ROUND,
                                          D2D1_CAP_STYLE_ROUND,
                                          D2D1_LINE_JOIN_ROUND,
                                          10.0f,
                                          D2D1_DASH_STYLE_SOLID,
                                          0.0f};
    D2D1_STROKE_STYLE_PROPERTIES dash = round;
    dash.dashStyle = D2D1_DASH_STYLE_DASH;
    ok = ok && SUCCEEDED(r->d2d->CreateStrokeStyle(round, NULL, 0, &r->round)) &&
         SUCCEEDED(r->d2d->CreateStrokeStyle(dash, NULL, 0, &r->dash));
    // WIC only for the PNG of the smoke test; the app runs without it.
    CoCreateInstance(CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                     __uuidof(IWICImagingFactory), (void **)&r->wic);
    if (!ok) {
        wpw_render_free(r);
        return NULL;
    }
    return r;
}

extern "C" void wpw_render_free(wpw_render *r)
{
    if (r == NULL) {
        return;
    }
    for (size_t i = 0; i < r->icon_count; i++) {
        release(r->icons[i].geometry);
    }
    for (int i = 0; i < WPW_F_COUNT; i++) {
        release(r->formats[i]);
    }
    release(r->target);
    release(r->round);
    release(r->dash);
    release(r->fonts);
    release(r->wic);
    release(r->dw);
    release(r->d2d);
    free(r);
}

// ---- Icons ------------------------------------------------------------------

struct sink_ctx {
    ID2D1GeometrySink *sink;
    bool open;
};

static void p_move(void *c, float x, float y)
{
    sink_ctx *s = (sink_ctx *)c;
    if (s->open) {
        s->sink->EndFigure(D2D1_FIGURE_END_OPEN);
    }
    s->sink->BeginFigure(D2D1::Point2F(x, y), D2D1_FIGURE_BEGIN_HOLLOW);
    s->open = true;
}

static void p_line(void *c, float x, float y)
{
    ((sink_ctx *)c)->sink->AddLine(D2D1::Point2F(x, y));
}

static void p_cubic(void *c, float x1, float y1, float x2, float y2, float x, float y)
{
    ((sink_ctx *)c)
        ->sink->AddBezier(
            D2D1::BezierSegment(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), D2D1::Point2F(x, y)));
}

static void p_arc(void *c, float rx, float ry, float rotation, bool large, bool sweep, float x,
                  float y)
{
    D2D1_ARC_SEGMENT a = {D2D1::Point2F(x, y), D2D1::SizeF(rx, ry), rotation,
                          sweep ? D2D1_SWEEP_DIRECTION_CLOCKWISE
                                : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                          large ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL};
    ((sink_ctx *)c)->sink->AddArc(a);
}

static void p_close(void *c)
{
    sink_ctx *s = (sink_ctx *)c;
    if (s->open) {
        s->sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        s->open = false;
    }
}

static ID2D1PathGeometry *icon_geometry(wpw_render *r, const char *name)
{
    const char *d = wpw_icon_path(name);
    for (size_t i = 0; i < r->icon_count; i++) {
        if (r->icons[i].name == d) {
            return r->icons[i].geometry;
        }
    }
    ID2D1PathGeometry *g = NULL;
    ID2D1GeometrySink *sink = NULL;
    if (FAILED(r->d2d->CreatePathGeometry(&g)) || FAILED(g->Open(&sink))) {
        release(g);
        return NULL;
    }
    sink_ctx s = {sink, false};
    wpw_path_sink ps = {&s, p_move, p_line, p_cubic, p_arc, p_close};
    wpw_svg_path(d, &ps);
    if (s.open) {
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
    }
    sink->Close();
    sink->Release();
    if (r->icon_count < ICON_CACHE) {
        r->icons[r->icon_count].name = d;
        r->icons[r->icon_count].geometry = g;
        r->icon_count++;
    }
    return g;
}

// ---- Drawing ----------------------------------------------------------------

static D2D1_COLOR_F colour(wpw_colour c, bool dark)
{
    uint32_t v = WPW_THEME[dark ? 1 : 0][c];
    return D2D1::ColorF(v, 1.0f);
}

static D2D1_ROUNDED_RECT rrect(const wpw_rect &r, float radius, float inset)
{
    D2D1_ROUNDED_RECT rr = {
        D2D1::RectF(r.x + inset, r.y + inset, r.x + r.w - inset, r.y + r.h - inset), radius,
        radius};
    return rr;
}

static void draw(wpw_render *r, ID2D1RenderTarget *t, const wpw_layout *l, bool dark)
{
    ID2D1SolidColorBrush *brush = NULL;
    if (FAILED(t->CreateSolidColorBrush(colour(WPW_C_TEXT, dark), &brush))) {
        return;
    }
    int clips = 0;
    for (size_t i = 0; i < l->op_count; i++) {
        const wpw_op *o = &l->ops[i];
        brush->SetColor(colour(o->colour, dark));
        switch (o->kind) {
        case WPW_OP_FILL:
            if (o->radius > 0) {
                t->FillRoundedRectangle(rrect(o->r, o->radius, 0), brush);
            } else {
                t->FillRectangle(D2D1::RectF(o->r.x, o->r.y, o->r.x + o->r.w, o->r.y + o->r.h),
                                 brush);
            }
            break;
        case WPW_OP_STROKE: {
            float in = o->width / 2;
            t->DrawRoundedRectangle(rrect(o->r, o->radius > in ? o->radius - in : 0, in), brush,
                                    o->width, o->dashed ? r->dash : NULL);
            break;
        }
        case WPW_OP_LINE:
            t->DrawLine(D2D1::Point2F(o->r.x + 0.5f, o->r.y + 0.5f),
                        D2D1::Point2F(o->r.x + o->r.w + 0.5f, o->r.y + o->r.h + 0.5f), brush,
                        o->width);
            break;
        case WPW_OP_TEXT: {
            IDWriteTextLayout *layout = make_layout(r, o->font, o->text, o->r.w, o->r.h, o->flags);
            if (layout != NULL) {
                t->DrawTextLayout(D2D1::Point2F(o->r.x, o->r.y), layout, brush,
                                  D2D1_DRAW_TEXT_OPTIONS_CLIP);
                layout->Release();
            }
            break;
        }
        case WPW_OP_ICON: {
            ID2D1PathGeometry *g = icon_geometry(r, o->text);
            if (g != NULL) {
                D2D1_MATRIX_3X2_F old;
                t->GetTransform(&old);
                float s = o->r.w / 24.0f;
                t->SetTransform(D2D1::Matrix3x2F::Scale(s, s) *
                                D2D1::Matrix3x2F::Translation(o->r.x, o->r.y) *
                                *D2D1::Matrix3x2F::ReinterpretBaseType(&old));
                t->DrawGeometry(g, brush, o->width, r->round);
                t->SetTransform(old);
            }
            break;
        }
        case WPW_OP_CLIP:
            t->PushAxisAlignedClip(D2D1::RectF(o->r.x, o->r.y, o->r.x + o->r.w, o->r.y + o->r.h),
                                   D2D1_ANTIALIAS_MODE_ALIASED);
            clips++;
            break;
        case WPW_OP_UNCLIP:
            if (clips > 0) {
                t->PopAxisAlignedClip();
                clips--;
            }
            break;
        }
    }
    while (clips-- > 0) {
        t->PopAxisAlignedClip();
    }
    brush->Release();
}

extern "C" void wpw_render_resize(wpw_render *r, UINT width, UINT height)
{
    if (r->target != NULL) {
        r->target->Resize(D2D1::SizeU(width, height));
    }
}

extern "C" bool wpw_render_window(wpw_render *r, HWND hwnd, const wpw_layout *l, float dpi,
                                  bool dark)
{
    RECT rc;
    GetClientRect(hwnd, &rc);
    if (r->target == NULL || r->hwnd != hwnd) {
        release(r->target);
        D2D1_RENDER_TARGET_PROPERTIES p = D2D1::RenderTargetProperties();
        D2D1_HWND_RENDER_TARGET_PROPERTIES hp = D2D1::HwndRenderTargetProperties(
            hwnd, D2D1::SizeU((UINT32)(rc.right - rc.left), (UINT32)(rc.bottom - rc.top)),
            // Not waiting for the next vertical blank: a live resize draws
            // at every step of the drag, and the window manager composes
            // the frames anyway, so nothing tears.
            D2D1_PRESENT_OPTIONS_IMMEDIATELY);
        if (FAILED(r->d2d->CreateHwndRenderTarget(p, hp, &r->target))) {
            return false;
        }
        r->hwnd = hwnd;
    }
    r->target->SetDpi(dpi, dpi);
    r->target->BeginDraw();
    r->target->SetTransform(D2D1::Matrix3x2F::Identity());
    draw(r, r->target, l, dark);
    HRESULT hr = r->target->EndDraw();
    if (hr == (HRESULT)D2DERR_RECREATE_TARGET) {
        release(r->target);
        return false;
    }
    return SUCCEEDED(hr);
}

extern "C" bool wpw_render_png(wpw_render *r, const wpw_layout *l, float width, float height,
                               float scale, bool dark, const wchar_t *path)
{
    if (r->wic == NULL) {
        return false;
    }
    UINT pw = (UINT)(width * scale), ph = (UINT)(height * scale);
    IWICBitmap *bmp = NULL;
    ID2D1RenderTarget *t = NULL;
    IWICStream *stream = NULL;
    IWICBitmapEncoder *enc = NULL;
    IWICBitmapFrameEncode *frame = NULL;
    bool ok = SUCCEEDED(
        r->wic->CreateBitmap(pw, ph, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bmp));
    if (ok) {
        D2D1_RENDER_TARGET_PROPERTIES p = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f * scale, 96.0f * scale);
        ok = SUCCEEDED(r->d2d->CreateWicBitmapRenderTarget(bmp, p, &t));
    }
    if (ok) {
        t->BeginDraw();
        draw(r, t, l, dark);
        ok = SUCCEEDED(t->EndDraw());
    }
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppPBGRA;
    ok = ok && SUCCEEDED(r->wic->CreateStream(&stream)) &&
         SUCCEEDED(stream->InitializeFromFilename(path, GENERIC_WRITE)) &&
         SUCCEEDED(r->wic->CreateEncoder(GUID_ContainerFormatPng, NULL, &enc)) &&
         SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache)) &&
         SUCCEEDED(enc->CreateNewFrame(&frame, NULL)) && SUCCEEDED(frame->Initialize(NULL)) &&
         SUCCEEDED(frame->SetSize(pw, ph)) && SUCCEEDED(frame->SetPixelFormat(&fmt)) &&
         SUCCEEDED(frame->WriteSource(bmp, NULL)) && SUCCEEDED(frame->Commit()) &&
         SUCCEEDED(enc->Commit());
    release(frame);
    release(enc);
    release(stream);
    release(t);
    release(bmp);
    return ok;
}
