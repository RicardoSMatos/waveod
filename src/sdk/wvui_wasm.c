/*
 * A block's editor (sdk/wvui.h) as a WebAssembly module: the editor's own source, as the pedal builds it, with this
 * file in the firmware's place (tools/wvui_wasm.py builds the two). The table's functions are the page's (the
 * module's imports, "wvui"), which draws the editor's things itself; what the page calls is at the end.
 *
 * Only `format` is here and not the page's: a function with a list of arguments does not cross to the page.
 *
 * Which editor: -DWVUI_WASM_EDITOR=delay_editor, the name of its struct wvui_editor in its source; or, for a source
 * written for the firmware's build as one more editor (sdk/wvui.h: one struct wvui_entry named WVUI_ENTRY),
 * -DWVUI_WASM_ENTRY=name with the source built with -DWVUI_ENTRY=name: the module then says its block's id and the
 * word on its button too (wv_id, wv_name).
 */
#include "sdk/wvui.h"
#include "ui/editors/editors.h"
#include "sdk/wasm_fmaf.h"
#include <stdarg.h>
#include <stddef.h>

#ifdef WVUI_WASM_ENTRY
extern const struct wvui_entry WVUI_WASM_ENTRY;
#define EDITOR (WVUI_WASM_ENTRY.editor)
#else
extern const struct wvui_editor WVUI_WASM_EDITOR;
#define EDITOR (&WVUI_WASM_EDITOR)
#endif

#define PAGE(name) __attribute__((import_module("wvui"), import_name(#name)))
#define CALLED(name) __attribute__((export_name(#name)))

PAGE(param) int p_param(int i, struct wvui_param *out);
PAGE(set) void p_set(int i, float value);
PAGE(nudge) void p_nudge(int i, int steps);
PAGE(title) void p_title(const char *title, const char *note);
PAGE(changed) void p_changed(void);
PAGE(dock) void p_dock(int cell, const char *label, const char *value, float frac);
PAGE(dock_param) void p_dock_param(int cell, int i, int look, const char *note);
PAGE(dock_param_as) void p_dock_param_as(int cell, int i, const char *label, const char *value, const char *note,
                                         int steps, int at, int dead);
PAGE(box) wvui_obj *p_box(wvui_obj *parent, int x, int y, int w, int h, uint32_t colour, int radius);
PAGE(label) wvui_obj *p_label(wvui_obj *parent, int x, int y, int w, int font, uint32_t colour);
PAGE(text) void p_text(wvui_obj *label, const char *text);
PAGE(font) void p_font(wvui_obj *label, int font);
PAGE(colour) void p_colour(wvui_obj *o, uint32_t colour);
PAGE(place) void p_place(wvui_obj *o, int x, int y, int w, int h);
PAGE(show) void p_show(wvui_obj *o, int on);
PAGE(ring) void p_ring(wvui_obj *box, int width, uint32_t colour);
PAGE(on_draw) void p_on_draw(wvui_obj *box, wvui_draw_fn fn);
PAGE(on_touch) void p_on_touch(wvui_obj *box, wvui_touch_fn fn, int tag);
PAGE(redraw) void p_redraw(wvui_obj *box);
PAGE(text_width) int p_text_width(const char *text, int font);
PAGE(line_height) int p_line_height(int font);
PAGE(disc) void p_disc(wvui_gfx *g, int cx, int cy, int r, uint32_t fill, uint32_t edge, int edge_w);
PAGE(line) void p_line(wvui_gfx *g, int x1, int y1, int x2, int y2, int w, uint32_t colour);
PAGE(curve) void p_curve(wvui_gfx *g, int x, const int16_t *y, int n, int width, int w, uint32_t colour);
PAGE(word) void p_word(wvui_gfx *g, int x, int y, int w, const char *text, int font, uint32_t colour);
PAGE(fill) void p_fill(wvui_gfx *g, int x, int y, int w, int h, int radius, uint32_t colour);
PAGE(columns) void p_columns(wvui_gfx *g, int x, int y, const uint8_t *v, int n, int w, int down, uint32_t colour);
PAGE(status) int p_status(void *out, int size);
PAGE(tempo) int p_tempo(void);

/* ---------------------------------------------------------------- format: printf's %d %u %s %c %x (and %%) */

struct out {
    char *at, *end;
    int n;                                      /* what the whole text takes, as snprintf says it */
};

static void put(struct out *o, char c)
{
    if (o->at < o->end)
        *o->at++ = c;
    o->n++;
}

static void number(struct out *o, unsigned v, unsigned base)
{
    char d[12];
    int n = 0;
    do {
        const unsigned r = v % base;
        d[n++] = (char)(r < 10 ? '0' + r : 'a' + r - 10);
        v /= base;
    } while (v);
    while (n)
        put(o, d[--n]);
}

static int format(char *out, unsigned size, const char *fmt, ...)
{
    struct out o = { out, size ? out + size - 1 : out, 0 };
    va_list ap;
    va_start(ap, fmt);
    for (; *fmt; fmt++) {
        if (*fmt != '%') {
            put(&o, *fmt);
            continue;
        }
        fmt++;
        if (*fmt == 'd') {
            const int v = va_arg(ap, int);
            if (v < 0)
                put(&o, '-');
            number(&o, v < 0 ? 0u - (unsigned)v : (unsigned)v, 10);
        } else if (*fmt == 'u') {
            number(&o, va_arg(ap, unsigned), 10);
        } else if (*fmt == 'x') {
            number(&o, va_arg(ap, unsigned), 16);
        } else if (*fmt == 'c') {
            put(&o, (char)va_arg(ap, int));
        } else if (*fmt == 's') {
            const char *s = va_arg(ap, const char *);
            for (s = s ? s : "(null)"; *s; s++)
                put(&o, *s);
        } else if (*fmt == '%') {
            put(&o, '%');
        } else if (!*fmt) {
            break;
        }
    }
    va_end(ap);
    if (size)
        *o.at = 0;
    return o.n;
}

static const struct wvui table = {
    .size = sizeof(struct wvui),
    .param = p_param,
    .set = p_set,
    .nudge = p_nudge,
    .title = p_title,
    .changed = p_changed,
    .dock = p_dock,
    .dock_param = p_dock_param,
    .dock_param_as = p_dock_param_as,
    .box = p_box,
    .label = p_label,
    .text = p_text,
    .font = p_font,
    .colour = p_colour,
    .place = p_place,
    .show = p_show,
    .ring = p_ring,
    .on_draw = p_on_draw,
    .on_touch = p_on_touch,
    .redraw = p_redraw,
    .text_width = p_text_width,
    .line_height = p_line_height,
    .format = format,
    .disc = p_disc,
    .line = p_line,
    .curve = p_curve,
    .word = p_word,
    .fill = p_fill,
    .columns = p_columns,
    .status = p_status,
    .tempo = p_tempo,
};

/* ---------------------------------------------------------------- what the page calls */

#define STATE_MAX 65536                         /* an editor's state: more than any has (the pedal gives it a heap) */

static union {
    uint8_t bytes[STATE_MAX];
    uint64_t whole;                             /* (as a heap's block is placed) */
} state;

/* the editor as the page opens it on a block: 1 = it runs (sdk/wvui.h: what a firmware runs), its state zeroed */
CALLED(wv_start) int wv_start(void)
{
    const struct wvui_editor *e = EDITOR;
    if (!editor_runs(e, sizeof table) || e->state_size > STATE_MAX)
        return 0;
    for (unsigned i = 0; i < STATE_MAX; i++)
        state.bytes[i] = 0;
    return 1;
}

/* the block the editor is for and the word on its button: 0 = the module does not say (the page knows) */
CALLED(wv_id) uint32_t wv_id(void)
{
#ifdef WVUI_WASM_ENTRY
    return WVUI_WASM_ENTRY.id;
#else
    return 0;
#endif
}

CALLED(wv_name) const char *wv_name(void)
{
#ifdef WVUI_WASM_ENTRY
    return WVUI_WASM_ENTRY.name;
#else
    return 0;
#endif
}

CALLED(wv_flags) unsigned wv_flags(void)
{
    return EDITOR->flags;
}

CALLED(wv_create) void wv_create(int w, int h)
{
    EDITOR->create(state.bytes, &table, w, h);
}

CALLED(wv_open) void wv_open(int param)
{
    if (EDITOR->open)
        EDITOR->open(state.bytes, &table, param);
}

CALLED(wv_refresh) void wv_refresh(void)
{
    EDITOR->refresh(state.bytes, &table);
}

CALLED(wv_input) int wv_input(int kind, int control, int delta, int fast)
{
    const struct wvui_input in = { (uint8_t)kind, (uint8_t)control, (int16_t)delta, (int16_t)fast };
    return EDITOR->input(state.bytes, &table, &in);
}

/* 1 = the editor has one (the page need not keep calling) */
CALLED(wv_live) int wv_live(void)
{
    if (!EDITOR->live)
        return 0;
    EDITOR->live(state.bytes, &table);
    return 1;
}

/* a box's draw function (on_draw gave it to the page), on the page's g */
CALLED(wv_draw) void wv_draw(wvui_draw_fn fn, wvui_gfx *g, int w, int h)
{
    fn(state.bytes, &table, g, w, h);
}

/* a box's touch function (on_touch) */
CALLED(wv_touch) void wv_touch(wvui_touch_fn fn, int kind, int first, int tag, int x, int y, int dx, int dy)
{
    const struct wvui_touch t = { (uint8_t)kind, (uint8_t)first, (int16_t)tag, (int16_t)x, (int16_t)y,
                                  (int16_t)dx, (int16_t)dy };
    fn(state.bytes, &table, &t);
}
