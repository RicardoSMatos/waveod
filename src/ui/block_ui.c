/*
 * Block editors (sdk/wvui.h): the list of the blocks that have one, the screen that shows it and the table of
 * functions it is drawn with, which is all an editor sees of the firmware's UI.
 *
 * The screen: the top bar with the editor's title and the scene, the editor's area, the dock. One editor is built at
 * a time, when its screen is first shown for a block: its things live in the area until another block's editor
 * takes it, and its state (the editor's own memory, zeroed then) as long. Leaving and coming back finds both as they
 * were; when the screens are built again (the language, the theme) the editor makes its things again on the same
 * state. The screen closes when the block it shows is no longer there (the preset loaded, the slot's effect changed).
 *
 * Controls: knobs 1-3, MENU (turn and press) and EFX go to the editor; EXIT = back; the others as on every screen.
 */
#include "ui/block_ui.h"
#include "engine/cabir.h"
#include "ui/editors/editors.h"
#include "ui/i18n.h"
#include "ui/theme.h"
#include "ui/widgets/dock.h"
#include "ui/widgets/top_bar.h"
#include <stdarg.h>
#include <string.h>
#include "platform/sdram.h"
#include "ui/sdram_code.h"           /* last: this screen runs from SDRAM */

#define THINGS 24                               /* things of an editor with a draw or a touch function */

/* An editor and its block. first: the index (rig_param order) of the first of the block's own parameters in a slot,
   -1 = not its block. */
struct block_editor {
    int (*first)(const struct rig *r, int slot);
    const struct wvui_editor *editor;
    uint8_t count;                              /* the block's own parameters */
    uint16_t pill, hint;                        /* enum i18n_msg: block_ui_info */
};

static const struct block_editor editors[] = {
    { rig_mic_first, &mic_editor, CABIR_PARAMS, MSG_EDIT_MIC, MSG_EDIT_MIC_ROW },
};

struct thing {
    lv_obj_t *obj;
    wvui_draw_fn draw;
    wvui_touch_fn touch;
    int16_t tag;
};

struct wvui_gfx {
    lv_layer_t *layer;
    int x, y;                                   /* the thing's top left on the display */
};

static struct {
    struct ui_ctx *ui;
    lv_obj_t *area;
    struct dock dock;
    const struct block_editor *ed;              /* the editor built (its state kept), 0 = none */
    void *state;
    int slot, first;                            /* its block */
    uint32_t loads;                             /* rig->loads when it was built: another preset's slot is another block */
    int made;                                   /* its things are in the area */
    int opened, param;                          /* block_ui_open: tell the editor once it is built */
    int close;                                  /* the block is gone: back, from tick */
    struct thing things[THINGS];
    int nthings;
} s SDRAM_BSS;

static const struct wvui table;
static int showing(const struct ui_ctx *ui);

static int selected_slot(const struct ui_ctx *ui)
{
    return ui->sel < ui->topo.count ? ui->topo.node[ui->sel].slot : -1;
}

static const struct block_editor *find(const struct ui_ctx *ui, int slot, int *first)
{
    if (slot < 0)
        return 0;
    for (unsigned i = 0; i < sizeof editors / sizeof editors[0]; i++) {
        int k = editors[i].first(ui->rig, slot);
        if (k >= 0) {
            *first = k;
            return &editors[i];
        }
    }
    return 0;
}

int block_ui_info(const struct ui_ctx *ui, int slot, struct block_ui_info *out)
{
    int first;
    const struct block_editor *e = find(ui, slot, &first);
    if (!e)
        return 0;
    out->pill = T(e->pill);
    out->hint = T(e->hint);
    out->first = first;
    out->count = e->count;
    return 1;
}

void block_ui_open(struct ui_ctx *ui, int param)
{
    int first;
    if (!find(ui, selected_slot(ui), &first))
        return;
    s.opened = 1;
    s.param = param - first;
    ui_go(SCR_BLOCK);
}

/* ---------------------------------------------------------------- the table: what an editor calls */

static uint32_t colour(uint32_t c)
{
    if (!(c & WVUI_ROLE))
        return c;
    switch (c) {
    case WVUI_C_BG:      return C_BG;
    case WVUI_C_SURFACE: return C_SURFACE;
    case WVUI_C_SUNK:    return C_SUNK;
    case WVUI_C_RAISED:  return C_RAISED;
    case WVUI_C_PRIMARY: return C_PRIMARY;
    case WVUI_C_SECOND:  return C_SECOND;
    case WVUI_C_QUIET:   return C_QUIET;
    case WVUI_C_ACCENT:  return C_ACCENT;
    case WVUI_C_EDGE:    return C_EDGE;
    case WVUI_C_PICKED:  return C_PICKED_BG;
    case WVUI_C_DEEP:    return C_DEEP;
    case WVUI_C_BLOCK:   return theme_menu_color(s.ui->rig->preset.slot[s.slot].menu);
    default:             return C_BG;
    }
}

static const lv_font_t *font_of(int font)
{
    return font == WVUI_F_LABEL ? &font_label_14 : font == WVUI_F_TAG ? &font_tag_15 : &font_body_16;
}

static int t_param(int i, struct wvui_param *out)
{
    struct rig_param p;
    if (i < 0 || i >= s.ed->count || rig_param(s.ui->rig, s.slot, s.first + i, &p) != 0)
        return -1;
    out->value = p.value;
    out->min = p.def.min;
    out->max = p.def.max;
    out->step = p.def.step;
    out->frac = ui_param_frac(&p);
    memcpy(out->text, p.text, sizeof out->text);
    return 0;
}

static void t_set(int i, float value)
{
    if (i < 0 || i >= s.ed->count)
        return;
    rig_param_set(s.ui->rig, s.slot, s.first + i, value);
    ui_changed();
}

static void t_nudge(int i, int steps)
{
    if (i < 0 || i >= s.ed->count)
        return;
    rig_param_nudge(s.ui->rig, s.slot, s.first + i, steps);
    ui_changed();
}

static void t_title(const char *title, const char *note)
{
    char name[32];
    if (!note) {
        ui_slot_name(s.ui, s.slot, name, sizeof name);
        note = name;
    }
    top_bar_sub_note(title, note);
}

static void t_changed(void)
{
    ui_changed();
}

static void t_dock(int cell, const char *label, const char *value, float frac)
{
    if (cell >= 0 && cell < DOCK_CELLS)
        dock_set(&s.dock, cell, label, "", value, frac, colour(WVUI_C_BLOCK), 0);
}

static wvui_obj *t_box(wvui_obj *parent, int x, int y, int w, int h, uint32_t c, int radius)
{
    lv_obj_t *o = theme_box(parent ? (lv_obj_t *)parent : s.area, x, y, w, h, colour(c));
    if (radius != WVUI_R_NONE)
        lv_obj_set_style_radius(o, radius == WVUI_R_TILE ? R_TILE : R_CARD, 0);
    return (wvui_obj *)o;
}

static wvui_obj *t_label(wvui_obj *parent, int x, int y, int w, int font, uint32_t c)
{
    lv_obj_t *l = theme_label(parent ? (lv_obj_t *)parent : s.area, font_of(font), colour(c), 0);
    if (w > 0) {
        theme_one_line(l, w);
        if (x == WVUI_CENTER)
            lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    }
    if (x == WVUI_CENTER && y == WVUI_CENTER)
        lv_obj_center(l);
    else if (x == WVUI_CENTER)
        lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
    else if (y == WVUI_CENTER)
        lv_obj_align(l, LV_ALIGN_LEFT_MID, x, 0);
    else
        lv_obj_set_pos(l, x, y);
    return (wvui_obj *)l;
}

static int is_label(const lv_obj_t *o)
{
    return lv_obj_check_type(o, &lv_label_class);
}

static void t_text(wvui_obj *label, const char *text)
{
    theme_set_text((lv_obj_t *)label, text);
}

static void t_font(wvui_obj *label, int font)
{
    lv_obj_t *l = (lv_obj_t *)label;
    if (lv_obj_get_style_text_font(l, 0) != font_of(font))
        lv_obj_set_style_text_font(l, font_of(font), 0);
}

static void t_colour(wvui_obj *obj, uint32_t c)
{
    lv_obj_t *o = (lv_obj_t *)obj;
    if (is_label(o))
        theme_set_color(o, colour(c));
    else
        theme_set_bg(o, colour(c));
}

static void t_place(wvui_obj *obj, int x, int y, int w, int h)
{
    lv_obj_t *o = (lv_obj_t *)obj;
    if (x != WVUI_KEEP)
        lv_obj_set_x(o, x);
    if (y != WVUI_KEEP)
        lv_obj_set_y(o, y);
    if (w != WVUI_KEEP)
        lv_obj_set_width(o, w);
    if (h != WVUI_KEEP)
        lv_obj_set_height(o, h);
}

static void t_ring(wvui_obj *box, int width, uint32_t c)
{
    lv_obj_set_style_border_width((lv_obj_t *)box, width, 0);
    lv_obj_set_style_border_color((lv_obj_t *)box, rgb(colour(c)), 0);
}

/* the thing of an object, made when it has none; 0 = the list is full (an editor with more: raise THINGS) */
static struct thing *thing_of(lv_obj_t *o)
{
    for (int i = 0; i < s.nthings; i++)
        if (s.things[i].obj == o)
            return &s.things[i];
    LV_ASSERT_MSG(s.nthings < THINGS, "raise THINGS");
    if (s.nthings >= THINGS)
        return 0;
    struct thing *t = &s.things[s.nthings++];
    *t = (struct thing){ .obj = o };
    return t;
}

static void draw_cb(lv_event_t *e)
{
    const struct thing *t = lv_event_get_user_data(e);
    lv_area_t a;
    lv_obj_get_coords(t->obj, &a);
    struct wvui_gfx g = { lv_event_get_layer(e), a.x1, a.y1 };
    t->draw(s.state, &table, &g, lv_area_get_width(&a), lv_area_get_height(&a));
}

static void t_on_draw(wvui_obj *box, wvui_draw_fn fn)
{
    struct thing *t = thing_of((lv_obj_t *)box);
    if (!t)
        return;
    t->draw = fn;
    lv_obj_add_event_cb(t->obj, draw_cb, LV_EVENT_DRAW_MAIN_END, t);
}

static void touched(struct ui_ctx *ui, const struct gesture *g)
{
    const struct thing *t = &s.things[g->tag];
    lv_area_t a;
    if (!showing(ui))                           /* the block went under the finger: nothing of it is set */
        return;
    lv_obj_get_coords(t->obj, &a);
    struct wvui_touch w = {
        .kind = g->kind == GESTURE_TAP ? WVUI_TAP : g->kind == GESTURE_LONG ? WVUI_HOLD
                : g->kind == GESTURE_DRAG ? WVUI_DRAG : WVUI_DRAG_END,
        .first = (uint8_t)g->first,
        .tag = t->tag,
        .x = (int16_t)(g->x - a.x1),
        .y = (int16_t)(g->y - a.y1),
        .dx = (int16_t)g->dx,
        .dy = (int16_t)g->dy,
    };
    t->touch(s.state, &table, &w);
}

static void t_on_touch(wvui_obj *box, wvui_touch_fn fn, int tag)
{
    struct thing *t = thing_of((lv_obj_t *)box);
    if (!t)
        return;
    t->touch = fn;
    t->tag = (int16_t)tag;
    gesture_bind(t->obj, touched, (int)(t - s.things));
}

static void t_redraw(wvui_obj *box)
{
    lv_obj_invalidate((lv_obj_t *)box);
}

static int t_text_width(const char *text, int font)
{
    return lv_text_get_width(text, (uint32_t)strlen(text), font_of(font), 0);
}

static int t_line_height(int font)
{
    return lv_font_get_line_height(font_of(font));
}

static int t_format(char *out, unsigned size, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = lv_vsnprintf(out, size, fmt, ap);
    va_end(ap);
    return n;
}

static void t_disc(wvui_gfx *g, int cx, int cy, int r, uint32_t fill, uint32_t edge, int edge_w)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = LV_RADIUS_CIRCLE;
    d.bg_color = rgb(colour(fill));
    d.bg_opa = fill == WVUI_C_NONE ? LV_OPA_TRANSP : LV_OPA_COVER;
    d.border_color = rgb(colour(edge));
    d.border_width = edge == WVUI_C_NONE ? 0 : edge_w;
    lv_area_t a = { g->x + cx - r, g->y + cy - r, g->x + cx + r, g->y + cy + r };
    lv_draw_rect(g->layer, &d, &a);
}

static void t_line(wvui_gfx *g, int x1, int y1, int x2, int y2, int w, uint32_t c)
{
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.width = w;
    d.color = rgb(colour(c));
    d.round_start = d.round_end = 1;
    d.p1.x = g->x + x1, d.p1.y = g->y + y1, d.p2.x = g->x + x2, d.p2.y = g->y + y2;
    lv_draw_line(g->layer, &d);
}

static void t_curve(wvui_gfx *g, const int16_t *y, int n, int width, int w, uint32_t c)
{
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.width = w;
    d.round_start = d.round_end = 1;
    d.color = rgb(colour(c));
    for (int i = 1; i < n; i++) {
        d.p1.x = g->x + (width - 1) * (i - 1) / (n - 1);
        d.p2.x = g->x + (width - 1) * i / (n - 1);
        d.p1.y = g->y + y[i - 1];
        d.p2.y = g->y + y[i];
        lv_draw_line(g->layer, &d);
    }
}

static void t_word(wvui_gfx *g, int x, int y, int w, const char *text, int font, uint32_t c)
{
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font = font_of(font);
    d.color = rgb(colour(c));
    d.align = LV_TEXT_ALIGN_CENTER;
    d.text = text;
    lv_area_t a = { g->x + x, g->y + y, g->x + x + w - 1, g->y + y + lv_font_get_line_height(d.font) - 1 };
    lv_draw_label(g->layer, &d, &a);
}

static const struct wvui table = {
    .size = sizeof(struct wvui),
    .param = t_param,
    .set = t_set,
    .nudge = t_nudge,
    .title = t_title,
    .changed = t_changed,
    .dock = t_dock,
    .box = t_box,
    .label = t_label,
    .text = t_text,
    .font = t_font,
    .colour = t_colour,
    .place = t_place,
    .ring = t_ring,
    .on_draw = t_on_draw,
    .on_touch = t_on_touch,
    .redraw = t_redraw,
    .text_width = t_text_width,
    .line_height = t_line_height,
    .format = t_format,
    .disc = t_disc,
    .line = t_line,
    .curve = t_curve,
    .word = t_word,
};

/* ---------------------------------------------------------------- the screen */

static void create(struct ui_ctx *ui, lv_obj_t *root)
{
    s.ui = ui;
    s.area = theme_box(root, 0, UI_TOPBAR_H, WVUI_W, WVUI_H, C_BG);
    lv_obj_set_style_bg_opa(s.area, LV_OPA_TRANSP, 0);
    dock_create(&s.dock, root);
    s.made = 0;                                 /* the things went with the old root's (ui.c's rebuild) */
    s.nthings = 0;
}

_Static_assert(WVUI_W == UI_W && WVUI_H == UI_H - UI_TOPBAR_H - UI_DOCK_H, "the editors' area is what the bars leave");
_Static_assert(WVUI_GUTTER == UI_GUTTER && WVUI_GAP == UI_GAP && WVUI_KNOBS == DOCK_CELLS, "sdk/wvui.h: the screens'");

/* the editor of the block being edited, built when it is not the one built */
static void enter(struct ui_ctx *ui)
{
    int slot = selected_slot(ui), first = 0;
    const struct block_editor *e = find(ui, slot, &first);
    int opened = s.opened;
    s.opened = 0;
    s.close = !e;
    if (!e)
        return;
    if (e != s.ed || slot != s.slot || ui->rig->loads != s.loads) {     /* another block: its own state */
        void *state = lv_malloc(e->editor->state_size ? e->editor->state_size : 1);
        if (!state) {
            s.close = 1;
            return;
        }
        memset(state, 0, e->editor->state_size);
        if (s.state)
            lv_free(s.state);
        s.state = state;
        s.ed = e;
        s.slot = slot;
        s.loads = ui->rig->loads;
        if (s.made) {
            lv_obj_clean(s.area);
            s.made = 0;
        }
    }
    s.first = first;
    if (!s.made) {
        s.nthings = 0;
        s.made = 1;
        e->editor->create(s.state, &table);
    }
    if (opened && e->editor->open)
        e->editor->open(s.state, &table, s.param);
}

/* the editor built is the selected block's still */
static int showing(const struct ui_ctx *ui)
{
    int first = 0;
    return s.ed && s.made && !s.close && selected_slot(ui) == s.slot && ui->rig->loads == s.loads &&
           find(ui, s.slot, &first) == s.ed && first == s.first;
}

static void refresh(struct ui_ctx *ui)
{
    if (!showing(ui)) {
        s.close = 1;                            /* not from here: this may be the screen being shown (ui.c's show) */
        return;
    }
    s.ed->editor->refresh(s.state, &table);
    top_bar_scene();
}

static int input(struct ui_ctx *ui, const struct input_event *ev)
{
    struct wvui_input in = { 0 };
    if (!showing(ui))
        return 0;
    if (ev->type == IN_TURN && ev->id >= ENC_KNOB1 && ev->id < ENC_KNOB1 + WVUI_KNOBS) {
        in.kind = WVUI_TURN;
        in.control = (uint8_t)(WVUI_KNOB1 + ev->id - ENC_KNOB1);
    } else if (ev->type == IN_TURN && ev->id == ENC_MENU) {
        in.kind = WVUI_TURN;
        in.control = WVUI_MENU;
    } else if (ui_pressed(ev, BTN_MENU) || ui_pressed(ev, BTN_EFX)) {
        in.kind = WVUI_PRESS;
        in.control = ui_pressed(ev, BTN_MENU) ? WVUI_MENU : WVUI_EFX;
    } else {
        return 0;                               /* EXIT: back (ui.c) */
    }
    in.delta = ev->delta;
    in.fast = ev->fast;
    return s.ed->editor->input(s.state, &table, &in);
}

static void tick(struct ui_ctx *ui)
{
    (void)ui;
    if (s.close) {
        s.close = 0;
        ui_back();
    }
}

const struct screen screen_block = { create, enter, refresh, input, 0, tick };
