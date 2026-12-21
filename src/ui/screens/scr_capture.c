/*
 * MENU › Utilities › Capture (app/capture_job.h): a device in the FX loop (an amp, a preamp, a drive) captured into a
 * Clone slot, in the rounded style (ui/theme.h):
 *
 *   - the slot on a card: its number, its name (a tap renames it), what it holds; ‹ › or the knobs pick another, the
 *     list button opens every slot in a sheet (number, name, what it holds) to pick one;
 *   - "Listen to": the device through FX SEND / RETURN or the slot's clone, with the guitar (engine/capture_monitor.h:
 *     the preset is set aside while this screen is open and comes back as it was);
 *   - "Device type": an amp alone or with its cabinet (the analysis' output stage);
 *   - Capture (the MENU knob's ring: MENU press is it). A slot that holds something asks first (the button turns into
 *     Replace?, a second press goes ahead). The name is the next free "CAPTURE NN".
 *
 * While it captures (about seven minutes) the job owns the pedal: this screen is redrawn by its hook with the stage,
 * a bar and the time left; EXIT stops it. Then the result, and the A/B on the new clone.
 *
 * Controls: MENU turns or knob 1 = slot, knob 2 = listen to, knob 3 = device type, MENU press = capture, EXIT or
 * GLOBAL = back. Touch: the list, ‹ ›, the name, the segments, the button. In the list: MENU turns or knob 1 = the
 * cursor, MENU press = take it (Close on the last stop), EXIT = close.
 */
#include "app/capture_job.h"
#include "blocks/clone/clone_long.h"
#include "capture/capture_run.h"
#include "engine/capture_monitor.h"
#include "fw/catalog.h"
#include "fw/ir_fs.h"
#include "fw/ir_store.h"
#include "model/rig.h"
#include "nam/capture.h"
#include "platform/flash.h"
#include "ui/images/icons.h"
#include "ui/i18n.h"
#include "ui/theme.h"
#include "ui/ui_internal.h"
#include "ui/widgets/list_col.h"
#include "ui/widgets/segs.h"
#include "ui/widgets/sheet.h"
#include "ui/widgets/top_bar.h"
#include <string.h>
#include "platform/sdram.h"
#include "ui/sdram_code.h"           /* last: this screen runs from SDRAM */

#define X0        UI_GUTTER
#define W0        (UI_W - 2 * UI_GUTTER)
#define SLOT_Y    (UI_TOPBAR_H + 2)
#define SLOT_H    54
#define ARROW_W   44
#define CAP_Y     (SLOT_Y + SLOT_H + 8)        /* the segments' names */
#define SEGS_Y    (CAP_Y + 17)
#define SEGS_H    30
#define HALF_W    ((W0 - 12) / 2)
#define MID_Y     (SEGS_Y + SEGS_H + 10)       /* the hint or the stage, and the button */
#define BUTTON_H  44
#define BUTTON_PAD 20
#define RING      2
#define LH_12     14
#define BAR_Y     (UI_H - 10 - LH_12 - 4 - BAR_H)
#define BAR_H     8
#define FOOT_Y    (BAR_Y + BAR_H + 4)
#define L_ROW_H   34                            /* the list sheet's rows */
#define L_VIS     5
#define L_NO_W    34                            /* a row's number, then its name, then what it holds */
#define L_KIND_W  70
#define L_IN      (12 - LIST_COL_RING)
#define L_ROW_W   (UI_W - 2 * SHEET_PAD - LIST_COL_PAD - LIST_COL_END)
#define L_NAME_W  (L_ROW_W - 2 * LIST_COL_RING - 2 * L_IN - L_NO_W - L_KIND_W - 8)
#define L_OUTSIDE 1

enum { L_DEVICE, L_CLONE };
enum kind { K_EMPTY, K_CLONE, K_NAM };

static struct {
    struct ui_ctx *ui;
    lv_obj_t *card, *slot_no, *slot_name, *slot_kind, *list, *prev, *next;
    struct sheet sh;                /* the list of slots (on the top layer: made once) */
    struct list_col lc;
    lv_obj_t *row_no[LIST_COL_MAX], *row_kind[LIST_COL_MAX];
    const lv_font_t *l_font;
    int l_cur, l_top, l_h, l_end;   /* the cursor (IR_CLONE_SLOTS: Close), the first row shown, the sheet as set */
    lv_obj_t *cap_listen, *cap_type;
    struct segs listen, type;
    lv_obj_t *hint, *stage, *button, *button_text;
    lv_obj_t *track, *fill, *foot_l, *foot_r;
    int button_w;
    int slot, listen_to, cab;
    int confirm;                    /* the slot a first press asked about, -1 none */
    uint32_t loaded_off;            /* the data the A/B's clone was loaded from (catalog_data), 0 none */
    uint32_t loaded_gen;            /* fw/ir_fs.h irfs_generation then: Clone 25..33 are rewritten in place */
    int loaded_slot;
    int clone_ok;                   /* the A/B can play the slot's clone */
    uint32_t seen;                  /* capture_job_get's seq */
    int show_result;                /* the last capture's result shown until something changes */
} s SDRAM_BSS;

static void show(lv_obj_t *o, int on)
{
    if (on == !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN))
        return;
    if (on)
        lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static int text_w(const char *t, const lv_font_t *f)
{
    return lv_text_get_width(t, (uint32_t)strlen(t), f, 0);
}

static int busy(const struct cj_status *st)
{
    return st->stage >= CJ_BOOKED && st->stage <= CJ_SAVING && capture_job_busy();
}

/* ---------------------------------------------------------------- the slot */

static const uint8_t *slot_data(int slot, uint32_t *off)
{
    *off = catalog_data(&s.ui->rig->cat, MENU_CLONE, slot);
    return *off ? flash_ptr(*off, IRFS_CLONE_DATA) : 0;
}

static enum kind slot_kind(int slot)
{
    uint32_t off;
    const uint8_t *p = slot_data(slot, &off);
    if (!p)
        return K_EMPTY;
    return nam_capture_is(p, IRFS_CLONE_DATA) ? K_NAM : K_CLONE;
}

static void slot_name(int slot, char *out, unsigned size)
{
    char name[IR_FS_NAME_LEN + 1];
    struct catalog_item item;
    if (ir_fs_name(1, slot, name) == 0 && name[0])
        lv_snprintf(out, size, "%s", name);
    else if (catalog_item(&s.ui->rig->cat, MENU_CLONE, slot, &item) == 0)
        lv_snprintf(out, size, "%s", item.name);
    else
        out[0] = 0;
}

/* the next "CAPTURE NN" no slot is named */
static void auto_name(char out[CJ_NAME_LEN + 1])
{
    for (int n = 1; n < 100; n++) {
        lv_snprintf(out, CJ_NAME_LEN + 1, T(MSG_CAPTURE_AUTO_NAME), n);
        int taken = 0;
        for (int i = 0; i < IR_CLONE_SLOTS && !taken; i++) {
            char name[IR_FS_NAME_LEN + 1];
            taken = ir_fs_name(1, i, name) == 0 && strcmp(name, out) == 0;
        }
        if (!taken)
            return;
    }
}

/* the A/B's clone: the slot's capture loaded when it changed (a capture, a write from the Studio) */
static void monitor_load(void)
{
    uint32_t off;
    const uint8_t *p = slot_data(s.slot, &off);
    if (off == s.loaded_off && s.slot == s.loaded_slot && irfs_generation() == s.loaded_gen)
        return;
    s.loaded_gen = irfs_generation();
    s.loaded_off = off;
    s.loaded_slot = s.slot;
    s.clone_ok = p && !nam_capture_is(p, IRFS_CLONE_DATA) && capmon_load(p, IRFS_CLONE_DATA) == 0;
    if (!s.clone_ok)
        capmon_unload();
}

static void monitor_set(void)
{
    capmon_set(s.listen_to == L_CLONE ? CAPMON_CLONE : CAPMON_DEVICE);
}

/* ---------------------------------------------------------------- actions */

static void changed(struct ui_ctx *ui)
{
    s.confirm = -1;
    s.show_result = 0;
    ui->rev++;
}

static void pick_slot(struct ui_ctx *ui, int d)
{
    s.slot = ((s.slot + d) % IR_CLONE_SLOTS + IR_CLONE_SLOTS) % IR_CLONE_SLOTS;
    monitor_load();
    changed(ui);
}

static void pick_listen(struct ui_ctx *ui, int v)
{
    s.listen_to = v ? L_CLONE : L_DEVICE;
    monitor_set();
    ui->rev++;
}

static void pick_type(struct ui_ctx *ui, int v)
{
    s.cab = v != 0;
    changed(ui);
}

/* the virtual device of the simulator, which has no FX loop: a Clone capture in another slot (else none: nothing
   comes back, as with no cable) */
static const uint8_t *sim_device(uint32_t *size)
{
    *size = 0;
#ifdef WAVEOD_HOST
    for (int k = 1; k <= IR_CLONE_SLOTS; k++) {
        uint32_t off;
        const uint8_t *p = slot_data((s.slot + k) % IR_CLONE_SLOTS, &off);
        if (p && clone_long_is(p, IRFS_CLONE_DATA)) {
            *size = IRFS_CLONE_DATA;
            return p;
        }
    }
#endif
    return 0;
}

static void capture(struct ui_ctx *ui)
{
    struct cj_status st;
    capture_job_get(&st);
    if (busy(&st))
        return;
    if (slot_kind(s.slot) != K_EMPTY && s.confirm != s.slot) {
        s.confirm = s.slot;             /* asked: a second press replaces it */
        s.show_result = 0;
        ui->rev++;
        return;
    }
    char name[CJ_NAME_LEN + 1];
    auto_name(name);
    uint32_t size;
    const uint8_t *dev = sim_device(&size);
    if (capture_job_start(s.slot, s.cab, name, dev, size, 150) == 0) {
        s.confirm = -1;
        s.show_result = 1;
    }
    ui->rev++;
}

/* ---------------------------------------------------------------- the list of slots */

static void list_open(struct ui_ctx *ui)
{
    int all_fit = 1;
    char name[40];
    for (int i = 0; i < IR_CLONE_SLOTS && all_fit; i++) {
        slot_name(i, name, sizeof name);
        all_fit = list_col_fits(name, L_NAME_W);
    }
    s.l_font = list_col_font(all_fit);
    s.l_cur = s.slot;
    s.l_top = s.l_cur - s.lc.vis / 2;       /* the slot in the middle, where it can be */
    list_col_clamp(&s.l_top, s.lc.vis, IR_CLONE_SLOTS);
    s.l_h = -1;                             /* the language may have changed: set again */
    sheet_open(&s.sh);
    ui->rev++;
}

static void list_take(struct ui_ctx *ui, int i)
{
    sheet_close(&s.sh);
    if (i >= 0 && i < IR_CLONE_SLOTS && i != s.slot) {
        s.slot = i;
        monitor_load();
        changed(ui);
    }
    ui->rev++;
}

static void on_sheet(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind == GESTURE_TAP)
        list_take(ui, -1);
}

static void on_list_rows(struct ui_ctx *ui, const struct gesture *g)
{
    struct gesture at = *g;                 /* the list sits in the sheet: its rows from the sheet's top */
    at.y -= lv_obj_get_y(s.sh.box);
    int i = list_col_touch(&s.lc, &at, &s.l_top, IR_CLONE_SLOTS);
    if (i >= 0)
        list_take(ui, i);
    else if (i == -2)
        ui->rev++;
}

static void list_refresh(void)
{
    int h = SHEET_BODY_Y + 2 * LIST_COL_PAD + s.lc.vis * L_ROW_H + SHEET_BOTTOM, end = s.l_cur >= IR_CLONE_SLOTS;
    if (h != s.l_h || end != s.l_end) {     /* sheet_set lays Close out again: only on a change */
        s.l_h = h;
        s.l_end = end;
        sheet_set(&s.sh, h, T(MSG_CAPTURE_LIST_TITLE), T(MSG_TOP_CLOSE), end);
    }
    list_col_clamp(&s.l_top, s.lc.vis, IR_CLONE_SLOTS);
    char no[8], name[40];
    for (int r = 0; r < s.lc.vis; r++) {
        int i = s.l_top + r;
        enum kind k = slot_kind(i);
        int lit = i == s.slot;
        list_col_paint(&s.lc, r, lit ? C_ACCENT_BG : 0, i == s.l_cur);
        lv_snprintf(no, sizeof no, "%d", i + 1);
        theme_set_text(s.row_no[r], no);
        theme_set_color(s.row_no[r], lit ? C_ACCENT : C_SECOND);
        slot_name(i, name, sizeof name);
        list_col_name(&s.lc, r, s.l_font, L_IN + L_NO_W, L_NAME_W, k == K_EMPTY ? T(MSG_CAPTURE_EMPTY) : name);
        theme_set_color(s.lc.rows[r].name, k == K_EMPTY ? C_QUIET : lit ? C_ACCENT : C_PRIMARY);
        theme_set_text(s.row_kind[r], k == K_NAM ? T(MSG_CAPTURE_KIND_NAM) : k == K_CLONE ? T(MSG_CAPTURE_KIND_CLONE) : "");
        lv_obj_align(s.row_kind[r], LV_ALIGN_RIGHT_MID, -L_IN, 0);
    }
    list_col_thumb(&s.lc, s.l_top, IR_CLONE_SLOTS);
}

static int list_input(struct ui_ctx *ui, const struct input_event *ev)
{
    int d = ui_turned(ev, ENC_MENU);
    if (!d)
        d = ui_turned(ev, ENC_KNOB1);
    if (d) {
        s.l_cur += ev->fast ? ev->fast : d;
        s.l_cur = s.l_cur < 0 ? 0 : s.l_cur > IR_CLONE_SLOTS ? IR_CLONE_SLOTS : s.l_cur;
        if (s.l_cur < IR_CLONE_SLOTS)
            list_col_keep(&s.l_top, s.l_cur, s.lc.vis, IR_CLONE_SLOTS);
        ui->rev++;
        return 1;
    }
    if (ui_pressed(ev, BTN_MENU)) {
        list_take(ui, s.l_cur);
        return 1;
    }
    if (ui_pressed(ev, BTN_EXIT) || ui_pressed(ev, BTN_GLOBAL)) {
        list_take(ui, -1);
        return 1;
    }
    return 1;                               /* the screen under it takes nothing while it is open */
}

static void list_create_once(void)
{
    if (s.sh.dim)
        return;
    sheet_create(&s.sh, on_sheet, L_OUTSIDE);
    list_col_create(&s.lc, s.sh.box, SHEET_PAD, SHEET_BODY_Y, UI_W - 2 * SHEET_PAD, L_ROW_H, L_VIS, on_list_rows);
    theme_set_bg(s.lc.card, C_RAISED);
    for (int r = 0; r < LIST_COL_MAX; r++) {
        lv_obj_t *box = s.lc.rows[r].box;
        s.row_no[r] = theme_label(box, &font_body_16, C_SECOND, 0);
        lv_obj_set_pos(s.row_no[r], L_IN, (list_col_in_h(&s.lc) - lv_font_get_line_height(&font_body_16)) / 2);
        s.row_kind[r] = theme_label(box, &font_label_14, C_SECOND, 0);
    }
}

/* ---------------------------------------------------------------- touch */

static void on_list(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind == GESTURE_TAP)
        list_open(ui);
}

static void on_prev(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind == GESTURE_TAP)
        pick_slot(ui, -1);
}

static void on_next(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind == GESTURE_TAP)
        pick_slot(ui, 1);
}

static void on_name(struct ui_ctx *ui, const struct gesture *g)
{
    (void)ui;
    if (g->kind == GESTURE_TAP && slot_kind(s.slot) != K_EMPTY)
        ui_name_clone(s.slot);
}

static void on_listen(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind == GESTURE_TAP)
        pick_listen(ui, g->tag);
}

static void on_type(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind == GESTURE_TAP)
        pick_type(ui, g->tag);
}

static void on_button(struct ui_ctx *ui, const struct gesture *g)
{
    if (g->kind == GESTURE_TAP)
        capture(ui);
}

/* ---------------------------------------------------------------- screen */

static lv_obj_t *arrow(lv_obj_t *card, int x, const lv_image_dsc_t *icon, gesture_handler fn)
{
    lv_obj_t *b = theme_box(card, x, (SLOT_H - 2 * RING - 40) / 2, ARROW_W, 40, C_RAISED);
    lv_obj_set_style_radius(b, R_TILE, 0);
    gesture_bind(b, fn, 0);
    lv_obj_t *i = theme_icon(b, icon, C_PRIMARY);
    lv_obj_center(i);
    return b;
}

static void draw_now(void)
{
    if (!s.ui || s.ui->current != SCR_CAPTURE)
        return;
    screen_capture.refresh(s.ui);
    lv_refr_now(NULL);
}

static void create(struct ui_ctx *ui, lv_obj_t *root)
{
    s.ui = ui;
    s.card = theme_box(root, X0, SLOT_Y, W0, SLOT_H, C_SURFACE);
    lv_obj_set_style_radius(s.card, R_CARD, 0);
    s.slot_no = theme_label(s.card, &font_label_14, C_SECOND, 0);
    lv_obj_set_pos(s.slot_no, 12, 6);
    s.slot_name = theme_label(s.card, &font_value_20, C_PRIMARY, 0);
    lv_label_set_long_mode(s.slot_name, LV_LABEL_LONG_DOT);
    lv_obj_set_size(s.slot_name, W0 - 3 * ARROW_W - 136, lv_font_get_line_height(&font_value_20));
    lv_obj_set_pos(s.slot_name, 12, 22);
    lv_obj_add_flag(s.slot_name, LV_OBJ_FLAG_CLICKABLE);
    gesture_bind(s.slot_name, on_name, 0);
    s.slot_kind = theme_label(s.card, &font_label_14, C_SECOND, 0);
    s.list = arrow(s.card, W0 - 2 * RING - 3 * ARROW_W - 16, &icon_menu, on_list);
    s.prev = arrow(s.card, W0 - 2 * RING - 2 * ARROW_W - 10, &icon_prev_16, on_prev);
    s.next = arrow(s.card, W0 - 2 * RING - ARROW_W - 4, &icon_next_16, on_next);

    s.cap_listen = theme_label(root, &font_label_14, C_SECOND, 0);
    lv_obj_set_pos(s.cap_listen, X0 + 2, CAP_Y);
    s.cap_type = theme_label(root, &font_label_14, C_SECOND, 0);
    lv_obj_set_pos(s.cap_type, X0 + HALF_W + 12 + 2, CAP_Y);
    segs_create(&s.listen, root, SEGS_Y, SEGS_H, &font_label_14, on_listen);
    segs_create(&s.type, root, SEGS_Y, SEGS_H, &font_label_14, on_type);

    int bw = text_w(T(MSG_CAPTURE_BUTTON), &font_body_16), rw = text_w(T(MSG_CAPTURE_REPLACE), &font_body_16),
        cw = text_w(T(MSG_CAPTURE_CANCEL_HINT), &font_body_16);
    bw = bw > rw ? bw : rw;
    s.button_w = 2 * BUTTON_PAD + (bw > cw ? bw : cw);
    s.button = theme_box(root, UI_W - X0 - s.button_w, MID_Y, s.button_w, BUTTON_H, C_ACCENT);
    lv_obj_set_style_radius(s.button, R_CARD, 0);
    lv_obj_set_style_border_width(s.button, RING, 0);   /* the MENU knob's ring: MENU press is it */
    lv_obj_set_style_border_color(s.button, rgb(C_PRIMARY), 0);
    gesture_bind(s.button, on_button, 0);
    s.button_text = theme_label(s.button, &font_body_16, C_BG, 0);
    lv_obj_center(s.button_text);

    int tw = W0 - s.button_w - 14;
    s.stage = theme_label(root, &font_value_20, C_PRIMARY, 0);
    lv_label_set_long_mode(s.stage, LV_LABEL_LONG_DOT);
    lv_obj_set_size(s.stage, tw, lv_font_get_line_height(&font_value_20));
    lv_obj_set_pos(s.stage, X0 + 2, MID_Y);
    s.hint = theme_label(root, &font_label_14, C_SECOND, 0);
    lv_label_set_long_mode(s.hint, LV_LABEL_LONG_DOT);
    lv_obj_set_size(s.hint, tw, 4 * LH_12);
    lv_obj_set_pos(s.hint, X0 + 2, MID_Y);

    s.track = theme_box(root, X0, BAR_Y, W0, BAR_H, C_SURFACE);
    lv_obj_set_style_radius(s.track, R_TILE, 0);
    s.fill = theme_box(s.track, 0, 0, 0, BAR_H, C_ACCENT);
    lv_obj_set_style_radius(s.fill, R_TILE, 0);
    s.foot_l = theme_label(root, &font_label_14, C_SECOND, 0);
    lv_obj_set_pos(s.foot_l, X0 + 2, FOOT_Y);
    s.foot_r = theme_label(root, &font_label_14, C_SECOND, 0);
    lv_obj_align(s.foot_r, LV_ALIGN_TOP_RIGHT, -X0 - 2, FOOT_Y);
    s.slot = IR_CLONE_SLOTS - 1;
    s.confirm = -1;
    s.loaded_slot = -1;
    list_create_once();
}

static void enter(struct ui_ctx *ui)
{
    s.ui = ui;
    s.loaded_slot = -1;                     /* loaded again: the slot may have changed meanwhile */
    s.confirm = -1;
    struct cj_status st;
    capture_job_get(&st);
    s.seen = st.seq;
    if (busy(&st)) {                        /* one booked from the editor opened this screen: shown as it goes */
        s.slot = st.slot;
        s.cab = st.cab;
        s.show_result = 1;
    }
    monitor_load();
    monitor_set();
    capture_job_on_draw(draw_now);
}

static void leave(struct ui_ctx *ui)
{
    (void)ui;
    sheet_close(&s.sh);
    capmon_set(CAPMON_OFF);                 /* the preset plays again, as it was */
    capture_job_on_draw(0);
}

static void tick(struct ui_ctx *ui)
{
    struct cj_status st;
    capture_job_get(&st);
    if (st.seq != s.seen) {
        s.seen = st.seq;
        if (st.stage == CJ_DONE && st.slot == s.slot) {
            s.loaded_slot = -1;             /* the new capture on the A/B, the clone side */
            monitor_load();
            s.listen_to = s.clone_ok ? L_CLONE : s.listen_to;
            monitor_set();
        }
        ui->rev++;
    }
    static uint32_t at;
    uint32_t now = lv_tick_get();
    if (now - at >= 500) {                  /* a write from the Studio meanwhile */
        at = now;
        uint32_t off;
        slot_data(s.slot, &off);
        if (off != s.loaded_off || irfs_generation() != s.loaded_gen) {
            monitor_load();
            ui->rev++;
        }
    }
}

static void minutes(char *out, unsigned size, uint32_t ms)
{
    uint32_t sec = ms / 1000u;
    lv_snprintf(out, size, "%u:%02u", (unsigned)(sec / 60u), (unsigned)(sec % 60u));
}

static void result_text(const struct cj_status *st, char *out, unsigned size, uint32_t *colour)
{
    *colour = C_CLIP;
    if (st->stage == CJ_DONE) {
        uint32_t sec = st->ms / 1000u;
        lv_snprintf(out, size, T(MSG_CAPTURE_DONE), st->slot + 1, st->name, (int)(sec / 60u), (int)(sec % 60u));
        *colour = C_SECOND;
    } else if (st->stage == CJ_CANCELLED) {
        lv_snprintf(out, size, "%s", T(MSG_CAPTURE_CANCELLED));
        *colour = C_SECOND;
    } else if (st->result == RUN_CLIPPED) {
        lv_snprintf(out, size, "%s", T(MSG_CAPTURE_ERR_CLIPPED));
    } else if (st->result == RUN_NO_SIGNAL || st->result == RUN_RECORD_FAILED) {
        lv_snprintf(out, size, "%s", T(MSG_CAPTURE_ERR_NO_SIGNAL));
    } else if (st->result == RUN_NO_MEMORY) {
        lv_snprintf(out, size, "%s", T(MSG_CAPTURE_ERR_MEMORY));
    } else if (st->result == CJ_WRITE_FAILED) {
        lv_snprintf(out, size, "%s", T(MSG_CAPTURE_ERR_WRITE));
    } else {
        lv_snprintf(out, size, T(MSG_CAPTURE_ERR_FAILED), st->result);
    }
}

static void refresh(struct ui_ctx *ui)
{
    (void)ui;
    struct cj_status st;
    capture_job_get(&st);
    int on = busy(&st);
    int slot = on ? st.slot : s.slot;
    top_bar_sub_note(T(MSG_CAPTURE_TITLE), T(MSG_UTILS_TITLE));

    /* the slot */
    char text[200], name[40];
    lv_snprintf(text, sizeof text, T(MSG_CAPTURE_SLOT), slot + 1);
    theme_set_text(s.slot_no, text);
    enum kind k = slot_kind(slot);
    slot_name(slot, name, sizeof name);
    theme_set_text(s.slot_name, k == K_EMPTY ? T(MSG_CAPTURE_EMPTY) : name);
    theme_set_color(s.slot_name, k == K_EMPTY ? C_QUIET : C_PRIMARY);
    theme_set_text(s.slot_kind, k == K_NAM ? T(MSG_CAPTURE_KIND_NAM) : k == K_CLONE ? T(MSG_CAPTURE_KIND_CLONE) : "");
    lv_obj_align(s.slot_kind, LV_ALIGN_RIGHT_MID, -(3 * ARROW_W + 30), 0);
    show(s.list, !on);
    show(s.prev, !on);
    show(s.next, !on);

    /* the segments */
    theme_set_text(s.cap_listen, T(MSG_CAPTURE_LISTEN));
    theme_set_text(s.cap_type, T(MSG_CAPTURE_TYPE));
    const char *ln[2] = { T(MSG_CAPTURE_DEVICE), T(MSG_CAPTURE_CLONE) };
    const char *tn[2] = { T(MSG_CAPTURE_AMP), T(MSG_CAPTURE_AMP_CAB) };
    unsigned lq = on ? 3u : s.clone_ok ? 0u : 2u, tq = on ? (s.cab ? 1u : 2u) : 0u;
    segs_fill(&s.listen, ln, 2, 1u << s.listen_to, lq, X0, HALF_W);
    segs_fill(&s.type, tn, 2, 1u << s.cab, tq, X0 + HALF_W + 12, HALF_W);
    segs_show(&s.listen, 1);
    segs_show(&s.type, 1);

    /* the stage or the hint, the button */
    uint32_t colour = C_SECOND;
    int stage_on = 0;
    if (on) {
        uint16_t m = st.stage == CJ_RECORDING || st.stage == CJ_BOOKED ? MSG_CAPTURE_ST_RECORDING
                     : st.stage == CJ_ANALYSING ? MSG_CAPTURE_ST_ANALYSING
                     : st.stage == CJ_TUNING ? MSG_CAPTURE_ST_TUNING : MSG_CAPTURE_ST_SAVING;
        theme_set_text(s.stage, T(m));
        stage_on = 1;
        text[0] = 0;
    } else if (s.show_result && (st.stage == CJ_DONE || st.stage == CJ_FAILED || st.stage == CJ_CANCELLED)) {
        uint16_t m = st.stage == CJ_DONE ? MSG_CAPTURE_ST_DONE : st.stage == CJ_CANCELLED ? MSG_CAPTURE_ST_CANCELLED
                                                                                         : MSG_CAPTURE_ST_FAILED;
        theme_set_text(s.stage, T(m));
        stage_on = 1;
        result_text(&st, text, sizeof text, &colour);
    } else if (s.confirm == s.slot) {
        lv_snprintf(text, sizeof text, T(MSG_CAPTURE_HINT_REPLACE), name);
        colour = C_ACCENT;
    } else if (k == K_NAM && s.listen_to == L_CLONE) {
        lv_snprintf(text, sizeof text, "%s", T(MSG_CAPTURE_HINT_NAM));
    } else {
        lv_snprintf(text, sizeof text, "%s", T(MSG_CAPTURE_HINT_CONNECT));
    }
    show(s.stage, stage_on);
    lv_obj_set_y(s.hint, stage_on ? MID_Y + lv_font_get_line_height(&font_value_20) + 2 : MID_Y);
    lv_obj_set_height(s.hint, (stage_on ? 3 : 4) * LH_12);
    theme_set_text(s.hint, text);
    theme_set_color(s.hint, colour);
    theme_set_color(s.stage, st.stage == CJ_FAILED && !on ? C_CLIP : C_PRIMARY);

    int ask = !on && s.confirm == s.slot;
    theme_set_text(s.button_text, T(on ? MSG_CAPTURE_CANCEL_HINT : ask ? MSG_CAPTURE_REPLACE : MSG_CAPTURE_BUTTON));
    theme_set_bg(s.button, on ? C_SURFACE : ask ? C_CLIP : C_ACCENT);
    theme_set_color(s.button_text, on ? C_PRIMARY : C_BG);

    /* the bar and the time */
    int bar = on || (s.show_result && st.stage == CJ_DONE);
    show(s.track, bar);
    int w = bar ? (int)((uint32_t)W0 * (st.permille > 1000 ? 1000u : st.permille) / 1000u) : 0;
    lv_obj_set_width(s.fill, w);
    show(s.fill, w > 0);
    char l[48], r[48];
    l[0] = r[0] = 0;
    if (on) {
        minutes(l, sizeof l, st.ms);
        if (st.left_ms >= 60000u)
            lv_snprintf(r, sizeof r, T(MSG_CAPTURE_LEFT), (int)((st.left_ms + 30000u) / 60000u));
        else if (st.left_ms)
            lv_snprintf(r, sizeof r, "%s", T(MSG_CAPTURE_LEFT_SHORT));
    }
    theme_set_text(s.foot_l, l);
    theme_set_text(s.foot_r, r);
    lv_obj_align(s.foot_r, LV_ALIGN_TOP_RIGHT, -X0 - 2, FOOT_Y);
    if (on && sheet_shown(&s.sh))
        sheet_close(&s.sh);                 /* a capture booked from the editor meanwhile */
    if (sheet_shown(&s.sh))
        list_refresh();
}

static int input(struct ui_ctx *ui, const struct input_event *ev)
{
    struct cj_status st;
    capture_job_get(&st);
    if (busy(&st))
        return 1;                           /* the job reads EXIT itself */
    if (sheet_shown(&s.sh))
        return list_input(ui, ev);
    int d = ui_turned(ev, ENC_MENU);
    if (!d)
        d = ui_turned(ev, ENC_KNOB1);
    if (d) {
        pick_slot(ui, d);
        return 1;
    }
    if ((d = ui_turned(ev, ENC_KNOB2)) != 0) {
        pick_listen(ui, d > 0);
        return 1;
    }
    if ((d = ui_turned(ev, ENC_KNOB3)) != 0) {
        pick_type(ui, d > 0);
        return 1;
    }
    if (ui_pressed(ev, BTN_MENU)) {
        capture(ui);
        return 1;
    }
    if (ui_pressed(ev, BTN_EXIT) || ui_pressed(ev, BTN_GLOBAL)) {
        ui_back();
        return 1;
    }
    return 0;
}

const struct screen screen_capture = { create, enter, refresh, input, leave, tick };
