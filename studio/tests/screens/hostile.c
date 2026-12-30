/*
 * Screens that do what one should not, for tests/check_screens.py: each -DHOW is one. As anybody's could come in an
 * effect package, they are built for waveod Studio like any other (tools/wvui_wasm.py).
 */
#include "sdk/wvui.h"

enum { FINE, SPIN_LIVE, SPIN_CREATE, SPIN_DRAW, TRAP, BOXES, POINTS, COLUMNS, NOT_A_NUMBER, SETS, REFRESHES, NOT_ENDED, OTHER_BLOCK };

struct own {
    wvui_obj *box, *word;
    int n;
};

static void draw(void *state, const struct wvui *ui, wvui_gfx *g, int w, int h)
{
    struct own *s = state;
    ui->fill(g, 0, 0, w, h, 0, WVUI_C_ACCENT);
    if (HOW == SPIN_DRAW && s->n > 5)
        for (;;)
            __asm__ volatile("");
    if (HOW == POINTS)
        ui->curve(g, 0, (const int16_t *)state, 30000, w, 2, WVUI_C_ACCENT);
    if (HOW == COLUMNS)
        ui->columns(g, 0, 0, (const uint8_t *)state, 1000000, 1, 0, WVUI_C_ACCENT);
}

static void create(void *state, const struct wvui *ui, int w, int h)
{
    struct own *s = state;
    if (HOW == SPIN_CREATE)
        for (;;)
            __asm__ volatile("");
    s->box = ui->box(0, 10, 10, w - 20, h - 20, WVUI_C_SURFACE, 1);
    ui->on_draw(s->box, draw);
    s->word = ui->label(0, 20, 20, 0, WVUI_F_BODY, WVUI_C_PRIMARY);
    ui->text(s->word, "still here");
    if (HOW == BOXES)
        for (int i = 0; i < 1000000; i++)
            ui->box(s->box, i % 400, 0, 4, 4, WVUI_C_PRIMARY, 0);
}

static void refresh(void *state, const struct wvui *ui)
{
    static const char endless[] = { 'x', 'x', 'x', 'x' };
    struct own *s = state;
    if (HOW == NOT_ENDED)
        ui->text(s->word, endless);             /* (what comes after it in the memory, up to a zero) */
    if (HOW == REFRESHES)
        ui->changed();
    ui->dock_param(0, 0, WVUI_VALUE, 0);
}

static int input(void *state, const struct wvui *ui, const struct wvui_input *in)
{
    (void)state; (void)ui; (void)in;
    return 0;
}

static void live(void *state, const struct wvui *ui)
{
    struct own *s = state;
    s->n++;
    ui->redraw(s->box);
    if (HOW == SPIN_LIVE && s->n > 5)
        for (;;)
            __asm__ volatile("");
    if (HOW == TRAP && s->n > 5)
        __builtin_trap();
    if (HOW == NOT_A_NUMBER) {
        ui->set(0, __builtin_nanf(""));
        ui->set(0, __builtin_inff());
        ui->set(99, 1.0f);
        ui->set(-1, 1.0f);
    }
    if (HOW == SETS)
        for (int i = 0; i < 20000; i++)
            ui->set(0, (float)(i & 1));
}

static const struct wvui_editor editor = {
    WVUI_EDITOR, .state_size = sizeof(struct own), .flags = WVUI_PILLS,
    .create = create, .refresh = refresh, .input = input, .live = live,
};

const struct wvui_entry WVUI_ENTRY = { HOW == OTHER_BLOCK ? 0x57030001u : 0x5701ffffu, "Bad", &editor };
