#include "ui/widgets/edit_bar.h"
#include "model/control.h"
#include "ui/block_ui.h"
#include "ui/i18n.h"
#include "ui/images/icons.h"
#include "ui/theme.h"
#include "ui/widgets/top_bar.h"
#include <string.h>
#include "ui/sdram_code.h"           /* last: main-loop code, SDRAM */

#define BAR_R     (UI_W - UI_GUTTER)
#define PILL_PAD  11

static void show(lv_obj_t *o, int on)
{
    if (on == !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN))
        return;                             /* as it is: no redraw */
    if (on)
        lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static int text_w(const char *t, const lv_font_t *f)
{
    return lv_text_get_width(t, (uint32_t)strlen(t), f, 0);
}

static int selected_slot(const struct ui_ctx *ui)
{
    return ui->sel < ui->topo.count ? ui->topo.node[ui->sel].slot : -1;
}

static void on_model(struct ui_ctx *ui, const struct gesture *g)
{
    (void)ui;
    if (g->kind == GESTURE_TAP)
        ui_press(BTN_CTRL);
}

static void on_power(struct ui_ctx *ui, const struct gesture *g)
{
    (void)ui;
    if (g->kind == GESTURE_TAP)
        ui_press(BTN_EFX);
}

static void on_fav(struct ui_ctx *ui, const struct gesture *g)
{
    int slot = selected_slot(ui);
    if (g->kind == GESTURE_TAP && slot >= 0)
        ui_name_favorite(slot, -1);
}

static lv_obj_t *pill(lv_obj_t *root, int y, int w)
{
    lv_obj_t *o = theme_box(root, 0, y, w, PILLS_H, C_SURFACE);
    lv_obj_set_style_radius(o, R_ROUND, 0);
    return o;
}

/* a pill of one word, right of nothing yet: edit_bar_set places it */
static lv_obj_t *word_pill(lv_obj_t *root, int y, const char *word, lv_obj_t **text)
{
    lv_obj_t *o = pill(root, y, 2 * PILL_PAD + text_w(word, &font_body_16));
    lv_obj_t *t = theme_label(o, &font_body_16, C_PRIMARY, 0);
    lv_label_set_text(t, word);
    lv_obj_center(t);
    *text = t;
    return o;
}

void edit_bar_create(struct edit_bar *b, lv_obj_t *root, int y)
{
    block_pills_create(&b->pills, root, y);
    gesture_bind(b->pills.power, on_power, 0);
    gesture_bind(b->pills.model, on_model, 0);
    block_pills_show(&b->pills, 1, 1);
    b->spec = word_pill(root, y, T(MSG_EDIT_SPECTRUM), &b->spec_text);
    b->spec_x = (int16_t)(BAR_R - lv_obj_get_style_width(b->spec, 0));
    lv_obj_set_x(b->spec, b->spec_x);
    b->own = word_pill(root, y, "", &b->own_text);  /* its word: edit_bar_set, from the block's editor */
    b->own_w = 0;
    b->fav = pill(root, y, PILLS_H);
    lv_obj_center(theme_icon(b->fav, &icon_star, C_PRIMARY));
    gesture_bind(b->fav, on_fav, 0);
}

void edit_bar_show(struct edit_bar *b, int on)
{
    block_pills_show(&b->pills, on, on);
    show(b->spec, on);
    show(b->fav, on);
    if (!on) {
        show(b->own, 0);
        show(b->pills.page, 0);
    }
}

/* the pills from the right: Spectrum, the block's own editor, the star, the row; then On / Off and the effect from
   the left */
void edit_bar_set(struct edit_bar *b, struct ui_ctx *ui, int slot, int y, int row, int rows, int lit)
{
    const struct rig *r = ui->rig;
    struct block_ui_info own;
    int has_own = block_ui_info(ui, slot, &own);
    uint32_t c = theme_menu_color(r->preset.slot[slot].menu);
    block_pills_y(&b->pills, y);
    lv_obj_set_y(b->spec, y);
    lv_obj_set_y(b->own, y);
    lv_obj_set_y(b->fav, y);
    theme_set_bg(b->spec, lit & EDIT_BAR_SPEC ? C_ACCENT : C_SURFACE);
    theme_set_color(b->spec_text, lit & EDIT_BAR_SPEC ? C_BG : C_PRIMARY);
    int x = b->spec_x - PILLS_GAP;
    show(b->own, has_own);
    if (has_own) {
        if (strcmp(lv_label_get_text(b->own_text), own.pill) != 0) {
            lv_label_set_text(b->own_text, own.pill);
            b->own_w = (int16_t)(2 * PILL_PAD + text_w(own.pill, &font_body_16));
            lv_obj_set_width(b->own, b->own_w);
        }
        theme_set_bg(b->own, lit & EDIT_BAR_OWN ? C_ACCENT_BG : C_SURFACE);
        theme_set_color(b->own_text, lit & EDIT_BAR_OWN ? C_ACCENT : C_PRIMARY);
        x -= b->own_w;
        lv_obj_set_x(b->own, x);
        x -= PILLS_GAP;
    }
    x -= PILLS_H;
    lv_obj_set_x(b->fav, x);
    int right = block_pills_page(&b->pills, row, rows, x - PILLS_GAP);
    int pw = block_pills_power(&b->pills, r, slot, c, UI_GUTTER), mx = UI_GUTTER + pw + PILLS_GAP;
    char name[32];
    ui_slot_name(ui, slot, name, sizeof name);
    block_pills_model(&b->pills, name, r->preset.slot[slot].on, c, mx, right - mx - PILLS_MODEL_FIXED);
}

void edit_bar_title(struct ui_ctx *ui, int slot)
{
    const struct rig *r = ui->rig;
    char name[32], note[64], place[32];
    ui_slot_name(ui, slot, name, sizeof name);
    const char *cat = ui_menu_name(r->preset.slot[slot].menu);
    ui_place_text(ui, r->preset.route.cell[slot], place, sizeof place);
    if (place[0])
        lv_snprintf(note, sizeof note, "%s \xC2\xB7 %s", cat, place);
    else
        lv_snprintf(note, sizeof note, T(MSG_EDIT_NOTE_PLACE), cat, ui->sel + 1, r->preset.count);
    top_bar_sub_note(name, note);
    top_bar_scene();
}

void edit_param_source(const struct rig *r, int slot, int k, const struct rig_param *prm, char *out, unsigned size)
{
    int scene = rig_scene_param(r, slot, k), link = control_find_param(r, slot, prm->def.idx, 0);
    out[0] = 0;
    if (link >= 0) {
        int more = scene || control_find_param(r, slot, prm->def.idx, link + 1) >= 0;
        lv_snprintf(out, size, "%s%s", ui_key_name(r->preset.controls.c[link].key), more ? " +" : "");
    } else if (scene) {
        lv_snprintf(out, size, "%s", T(MSG_CHAIN_P_SCENE));
    }
}

int edit_param_dock(struct dock *d, int cell, const struct ui_ctx *ui, int slot, int k)
{
    const struct rig *r = ui->rig;
    struct rig_param p;
    char source[32];
    if (k < 0 || k >= rig_param_count(r, slot) || rig_param(r, slot, k, &p) != 0) {
        dock_empty(d, cell);
        return 0;
    }
    edit_param_source(r, slot, k, &p, source, sizeof source);
    dock_set_source(d, cell, p.def.name, source, C_ACCENT, p.text, ui_param_frac(&p), theme_menu_color(r->preset.slot[slot].menu),
                    0);
    return 1;
}
