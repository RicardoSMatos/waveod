/*
 * The screen of tests/screen_block.c, for tools/check_module_editor.py: a bar as high as the gain, over the block's
 * number. Every kind of address an editor may have is in it: functions, a table of texts, a table of functions, the
 * firmware's own maths. BROKEN: a tap on the bar fails (1: an undefined instruction, 2: it never comes back, 3: the
 * draw function after the tap). OTHER: another text, to tell the module's from one built into the firmware.
 */
#include "dsp/fmath.h"
#include "sdk/wvfx.h"
#include "sdk/wvui.h"

#ifndef SCREEN_BLOCK_N
#define SCREEN_BLOCK_N 0
#endif
#ifndef BROKEN
#define BROKEN 0
#endif

struct screen {
    wvui_obj *bar, *label;
    float gain, start;
    int refreshes, bad;
};

#ifdef OTHER
static const char *const names[] = { "other", "other", "other", "other" };
#else
static const char *const names[] = { "zero", "one", "two", "three" };
#endif

static float height_db(float v) { return (v + 24.0f) / 36.0f; }
static float height_linear(float v) { return expf(v * 0.11512925f) * 0.25f; }
static float (*const heights[])(float) = { height_db, height_linear };

static void draw(void *state, const struct wvui *ui, wvui_gfx *g, int w, int h)
{
    const struct screen *s = state;
    if (s->bad == 3)
        __builtin_trap();
    int top = (int)((1.0f - heights[SCREEN_BLOCK_N & 1](s->gain)) * (float)h);
    ui->fill(g, 0, top, w / 2, h - top, 0, SCREEN_BLOCK_N & 1 ? WVUI_C_ACCENT : WVUI_C_BLOCK);
    int16_t y[33];
    for (int i = 0; i < 33; i++)
        y[i] = (int16_t)((float)h * (0.5f - 0.4f * sinf((float)i * 0.19634954f * (float)(1 + SCREEN_BLOCK_N))));
    ui->curve(g, w / 2, y, 33, w / 2, 2, WVUI_C_PRIMARY);
}

static void touch(void *state, const struct wvui *ui, const struct wvui_touch *t)
{
    struct screen *s = state;
    if (t->kind == WVUI_DRAG) {
        if (t->first)
            s->start = s->gain;
        ui->set(0, s->start - (float)t->dy * 0.25f);
    }
    if (t->kind != WVUI_TAP)
        return;
    if (BROKEN == 1)
        __builtin_trap();
    if (BROKEN == 2)
        for (volatile int i = 0; ; i++) {}
    if (BROKEN == 3) {
        s->bad = 3;
        ui->redraw(s->bar);
    }
    ui->set(0, 0.0f);
}

static void create(void *state, const struct wvui *ui, int w, int h)
{
    struct screen *s = state;
    s->bar = ui->box(0, WVUI_GUTTER, 0, w - 2 * WVUI_GUTTER, h - 24, WVUI_C_SUNK, WVUI_R_CARD);
    s->label = ui->label(0, WVUI_GUTTER, h - 20, 200, WVUI_F_BODY, WVUI_C_PRIMARY);
    ui->on_draw(s->bar, draw);
    ui->on_touch(s->bar, touch, 0);
}

static void refresh(void *state, const struct wvui *ui)
{
    struct screen *s = state;
    struct wvui_param p;
    char text[40];
    if (ui->param(0, &p) != 0)
        return;
    s->gain = p.value;
    ui->format(text, sizeof text, "%s: %s", names[SCREEN_BLOCK_N & 3], p.text);
    ui->text(s->label, text);
    ui->dock_param(0, 0, WVUI_VALUE, 0);
    ui->dock_param(1, 1, WVUI_VALUE, 0);
    ui->dock_param(2, -1, WVUI_VALUE, 0);
    ui->redraw(s->bar);
}

static int input(void *state, const struct wvui *ui, const struct wvui_input *in)
{
    (void)state; (void)ui; (void)in;
    return 0;
}

static const struct wvui_editor editor = {
    WVUI_EDITOR, .state_size = sizeof(struct screen), .flags = WVUI_PILLS,
    .create = create, .refresh = refresh, .input = input,
};

const struct wvui_entry WVUI_ENTRY = { WVFX_ID(WVFX_FX, 0x7e00 + SCREEN_BLOCK_N), "Bar", &editor };