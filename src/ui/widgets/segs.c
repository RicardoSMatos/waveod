#include "ui/widgets/segs.h"
#include "ui/theme.h"
#include <string.h>
#include "ui/sdram_code.h"           /* last: main-loop code, SDRAM */

#define INSET     2                 /* the segments inside the box */
#define RING      2
#define C_PICKED  C_PICKED_BG       /* the chosen ones */
#define GROUND_SURFACE 0xFFFFFFFFu  /* segs.ground until segs_ground: the surface of the theme of now */

static uint32_t ground(const struct segs *g)
{
    return g->ground == GROUND_SURFACE ? C_SURFACE : g->ground;
}

static uint32_t picked(const struct segs *g)
{
    return g->tinted ? g->tint : C_PICKED;
}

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

void segs_create(struct segs *g, lv_obj_t *parent, int y, int h, const lv_font_t *font, gesture_handler fn)
{
    g->font = font;
    g->ring = 0;
    g->ground = GROUND_SURFACE;
    g->cursor = -2;
    g->lit = 0;
    g->tinted = 0;
    g->box = theme_box(parent, 0, y, h, h, C_SURFACE);
    lv_obj_set_style_radius(g->box, R_TILE, 0);
    for (int i = 0; i < SEGS_MAX; i++) {
        g->seg[i] = theme_box(g->box, INSET, INSET, 20, h - 2 * INSET, C_SURFACE);
        lv_obj_set_style_radius(g->seg[i], R_TILE, 0);
        gesture_bind(g->seg[i], fn, i);
        g->text[i] = theme_label(g->seg[i], font, C_SECOND, 0);
        lv_obj_center(g->text[i]);
    }
    lv_obj_add_flag(g->box, LV_OBJ_FLAG_HIDDEN);
}

/* segment i at sx, w wide: its ground and text */
static void paint(struct segs *g, int i, const char *text, int sx, int w, int on, int quiet)
{
    show(g->seg[i], 1);
    g->lit = (uint8_t)((g->lit & ~(1u << i)) | (unsigned)(on != 0) << i);
    lv_obj_set_x(g->seg[i], sx);                    /* (LVGL leaves a value that is the same alone) */
    lv_obj_set_width(g->seg[i], w);
    theme_set_bg(g->seg[i], on ? picked(g) : ground(g));
    if (g->cursor > -2)                             /* the cursor's ring: its ground when not on it */
        theme_set_border(g->seg[i], i == g->cursor ? C_PRIMARY : on ? picked(g) : ground(g));
    theme_set_text(g->text[i], text);
    theme_set_color(g->text[i], quiet ? C_QUIET : on ? (g->tinted ? C_BG : C_PRIMARY) : C_SECOND);
}

static void box_at(struct segs *g, int x, int w)
{
    lv_obj_set_x(g->box, x);
    lv_obj_set_width(g->box, w);
    if (g->ring)
        lv_obj_set_width(g->ring, w);
}

int segs_width(const struct segs *g, const char *const *texts, int n, int pad)
{
    int w = 2 * INSET;
    for (int i = 0; i < n; i++)
        w += text_w(texts[i], g->font) + 2 * pad;
    return w;
}

int segs_lay(struct segs *g, const char *const *texts, int n, unsigned lit, unsigned quiet, int right, int pad)
{
    int w = segs_width(g, texts, n, pad), x = right - w, sx = INSET;
    box_at(g, x, w);
    for (int i = 0; i < SEGS_MAX; i++) {
        if (i >= n) {
            show(g->seg[i], 0);
            continue;
        }
        int sw = text_w(texts[i], g->font) + 2 * pad;
        paint(g, i, texts[i], sx, sw, lit >> i & 1, quiet >> i & 1);
        sx += sw;
    }
    return x;
}

void segs_fill(struct segs *g, const char *const *texts, int n, unsigned lit, unsigned quiet, int x, int w)
{
    box_at(g, x, w);
    int inner = w - 2 * INSET;
    for (int i = 0; i < SEGS_MAX; i++) {
        if (i >= n) {
            show(g->seg[i], 0);
            continue;
        }
        int x0 = i * inner / n, x1 = (i + 1) * inner / n;   /* the pixels left over spread among them */
        paint(g, i, texts[i], INSET + x0, x1 - x0, lit >> i & 1, quiet >> i & 1);
    }
}

void segs_tint(struct segs *g, int on, uint32_t color)
{
    g->tinted = (uint8_t)(on != 0);
    g->tint = color;
}

void segs_show(struct segs *g, int on)
{
    show(g->box, on);
}

void segs_ground(struct segs *g, uint32_t color)
{
    g->ground = color;
    theme_set_bg(g->box, color);
}

/* the ring: a frame of its own over the box's edge (the segments sit inside it), so nothing moves */
void segs_ringed(struct segs *g)
{
    g->ring = theme_box(g->box, 0, 0, lv_obj_get_style_width(g->box, 0), lv_obj_get_style_height(g->box, 0), C_BG);
    lv_obj_set_style_bg_opa(g->ring, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(g->ring, R_TILE, 0);
    lv_obj_set_style_border_width(g->ring, RING, 0);
    lv_obj_set_style_border_color(g->ring, rgb(C_PRIMARY), 0);
    lv_obj_add_flag(g->ring, LV_OBJ_FLAG_HIDDEN);
}

void segs_ring(struct segs *g, int on)
{
    if (g->ring)
        show(g->ring, on);
}

/* the cursor on segment i (-1 none): a white ring of the segment's own (the first call gives the segments their
   border, the same colour as their ground until the cursor is on one) */
void segs_cursor(struct segs *g, int i)
{
    if (g->cursor == -2)
        for (int k = 0; k < SEGS_MAX; k++)
            lv_obj_set_style_border_width(g->seg[k], RING, 0);
    g->cursor = (int8_t)(i < 0 ? -1 : i);
    for (int k = 0; k < SEGS_MAX; k++)
        theme_set_border(g->seg[k], k == g->cursor ? C_PRIMARY : (g->lit >> k & 1) ? C_PICKED : ground(g));
}