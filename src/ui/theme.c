#include "ui/theme.h"
#include "fw/library.h"
#include "platform/sdram.h"
#include "src/core/lv_obj_private.h"            /* an object's local styles, for theme_recolour */
#include "src/core/lv_obj_style_private.h"
#include <string.h>

/* The themes, by role (enum theme_role's order). Dark is the design's. Midnight: a blue-black ground, sky blue for
   what is active. Carbon: black and white, no colour but the blocks' own. Light: white cards on a warm grey, the
   amber deep enough to carry the ground's colour as text. TR_WARN stays an amber in all of them. */
static const uint32_t themes[THEME_COUNT][TR_COUNT] = {
    [THEME_DARK] = {
        0x0A0A09, 0x1F1E1C, 0x5E5C57, 0xEDEBE6, 0xF2AF48, 0x75DF8F, 0xFB5855, 0x1C1C1E, 0x141415,
        0x2C2C2E, 0xF5F5F7, 0xA1A1A6, 0x7C7C82, 0x33270F, 0xF2AF48, 0x48484A, 0x3A3A3C, 0x232325,
        0x8E8E93, 0x636366, 0xC7C7CC, 0x2B210E, 0xD9B77A, 0x93692C, 0x5C4520, 0x1A1204,
    },
    [THEME_MIDNIGHT] = {
        0x070A11, 0x182031, 0x56617B, 0xE4EAF5, 0x6FB8FF, 0x6FE3A0, 0xFF5C68, 0x151B28, 0x0E131D,
        0x232C3E, 0xF1F5FB, 0x9BA8BF, 0x727F98, 0x10263F, 0xF2AF48, 0x3C4960, 0x2F3A4F, 0x1B2232,
        0x8895AD, 0x5B6780, 0xC3CCDC, 0x2A220F, 0xD9B77A, 0x3B6189, 0x254465, 0x06121F,
    },
    [THEME_CARBON] = {
        0x040404, 0x1B1B1B, 0x626262, 0xEFEFEF, 0xFFFFFF, 0x75DF8F, 0xFF5A57, 0x171717, 0x0D0D0D,
        0x2B2B2B, 0xF6F6F6, 0xA9A9A9, 0x7B7B7B, 0x404040, 0xF2AF48, 0x4B4B4B, 0x383838, 0x212121,
        0x919191, 0x676767, 0xCBCBCB, 0x2B210E, 0xD9B77A, 0x808080, 0x555555, 0x101010,
    },
    [THEME_LIGHT] = {
        0xE8E6E1, 0xD3D1CB, 0x9D9B95, 0x1E1D1B, 0x9C4E00, 0x127A42, 0xD3302D, 0xFFFFFF, 0xF3F2EF,
        0xDCDAD5, 0x151517, 0x56565B, 0x6E6E74, 0xFCEBCF, 0xB86A00, 0xB4B2AC, 0xCFCDC7, 0xE5E3DE,
        0x606065, 0x8A8A8F, 0x3B3B40, 0xFAECCD, 0x6F4A00, 0xCB9B66, 0xE9C492, 0xFEFEFE,
    },
};

static uint8_t theme_id;
const uint32_t *theme_now = themes[THEME_DARK];

/* the blocks' colours on a light ground: oklch(0.50 0.14 h) / oklch(0.925 0.045 h), the hues below */
static const uint32_t light_bright[LIB_MAX_MENUS] = {
    [MENU_DYN] = 0x057176, [MENU_FX] = 0x8E4089, [MENU_WAH] = 0xA23950, [MENU_DRV] = 0xA43B38,
    [MENU_AMP] = 0x925004, [MENU_CAB] = 0x756208, [MENU_IR] = 0x756208, [MENU_EQ] = 0x1F7729,
    [MENU_MOD] = 0x704CA6, [MENU_DLY] = 0x0967A7, [MENU_RVB] = 0x0C7365, [MENU_CLONE] = 0xA24019,
    [MENU_LOOP] = 0x4C59B2, [MENU_SND] = 0x4C59B2, [MENU_RTN] = 0x4C59B2, [MENU_VOL] = 0x626A03,
};
static const uint32_t light_dim[LIB_MAX_MENUS] = {
    [MENU_DYN] = 0xC4F0F2, [MENU_FX] = 0xF8DCF5, [MENU_WAH] = 0xFEDDE0, [MENU_DRV] = 0xFEDDDA,
    [MENU_AMP] = 0xFEE0C9, [MENU_CAB] = 0xEFE7C5, [MENU_IR] = 0xEFE7C5, [MENU_EQ] = 0xD5EFD4,
    [MENU_MOD] = 0xEAE1FE, [MENU_DLY] = 0xD3E9FE, [MENU_RVB] = 0xC7F1E7, [MENU_CLONE] = 0xFDDFD4,
    [MENU_LOOP] = 0xDFE5FD, [MENU_SND] = 0xDFE5FD, [MENU_RTN] = 0xDFE5FD, [MENU_VOL] = 0xE5EAC9,
};

/* oklch(0.78 0.13 h) / oklch(0.24 0.045 h) of the design, converted to sRGB: the dark themes' */
static const uint32_t menu_bright[LIB_MAX_MENUS] = {
    [MENU_DYN] = 0x17D0D8, [MENU_FX] = 0xE698DF,  [MENU_WAH] = 0xFE93A4,  [MENU_DRV] = 0xFF958D,
    [MENU_AMP] = 0xF4A25C, [MENU_CAB] = 0xD1B64A, [MENU_IR] = 0xD1B64A,   [MENU_EQ] = 0x80CD82,
    [MENU_MOD] = 0xC4A4FE, [MENU_DLY] = 0x73BDFF, [MENU_RVB] = 0x36D2BA,  [MENU_CLONE] = 0xFD9976,
    [MENU_LOOP] = 0x9FB0FF, [MENU_SND] = 0x9FB0FF, [MENU_RTN] = 0x9FB0FF, [MENU_VOL] = 0xB5C159,
};
static const uint32_t menu_dark[LIB_MAX_MENUS] = {
    [MENU_DYN] = 0x002528, [MENU_FX] = 0x2B1729,  [MENU_WAH] = 0x31151A,  [MENU_DRV] = 0x321614,
    [MENU_AMP] = 0x2F1A07, [MENU_CAB] = 0x261F03, [MENU_IR] = 0x261F03,   [MENU_EQ] = 0x102511,
    [MENU_MOD] = 0x231A31, [MENU_DLY] = 0x0D2034, [MENU_RVB] = 0x002620,  [MENU_CLONE] = 0x31170E,
    [MENU_LOOP] = 0x191D34, [MENU_SND] = 0x191D34, [MENU_RTN] = 0x191D34, [MENU_VOL] = 0x1F2206,
};

static const uint32_t *bright_of(int theme)
{
    return theme == THEME_LIGHT ? light_bright : menu_bright;
}

static const uint32_t *dim_of(int theme)
{
    return theme == THEME_LIGHT ? light_dim : menu_dark;
}

void theme_set(int theme)
{
    theme_id = (uint8_t)(theme >= 0 && theme < THEME_COUNT ? theme : THEME_DARK);
    theme_now = themes[theme_id];
}

int theme_current(void)
{
    return theme_id;
}

uint32_t theme_menu_color(int menu)
{
    return menu >= 0 && menu < LIB_MAX_MENUS ? bright_of(theme_id)[menu] : C_TEXT;
}

uint32_t theme_menu_dim(int menu)
{
    return menu >= 0 && menu < LIB_MAX_MENUS ? dim_of(theme_id)[menu] : C_LINE;
}

uint32_t theme_led_colour(int led)
{
    /* enum led_colour: red, green, yellow, blue, magenta, cyan, white */
    static const uint32_t fixed[8] = { 0, 0, 0, 0, 0x5B8DEF, 0xD86BE0, 0x4FD1D9, 0 };
    static const uint8_t role[8] = { TR_OFF, TR_CLIP, TR_TUNED, TR_WARN, 0, 0, 0, TR_TEXT };
    if (led <= 0 || led >= 8)
        return C_OFF;
    return fixed[led] ? fixed[led] : theme_rgb(role[led]);
}

/* colour c of theme `from` as the theme of now has it (a role's, a block's), or c itself */
static uint32_t recoloured(uint32_t c, int from)
{
    for (int r = 0; r < TR_COUNT; r++)
        if (themes[from][r] == c)
            return theme_now[r];
    const uint32_t *b = bright_of(from), *d = dim_of(from);
    for (int m = 0; m < LIB_MAX_MENUS; m++) {
        if (b[m] && b[m] == c)
            return bright_of(theme_id)[m];
        if (d[m] && d[m] == c)
            return dim_of(theme_id)[m];
    }
    return c;
}

SDRAM_FUNC void theme_recolour(lv_obj_t *obj, int from)    /* main loop: SDRAM (the ITCM is the audio path's) */
{
    static const lv_style_prop_t props[] = {
        LV_STYLE_BG_COLOR, LV_STYLE_BG_GRAD_COLOR, LV_STYLE_BORDER_COLOR, LV_STYLE_OUTLINE_COLOR,
        LV_STYLE_SHADOW_COLOR, LV_STYLE_TEXT_COLOR, LV_STYLE_LINE_COLOR, LV_STYLE_ARC_COLOR,
        LV_STYLE_IMAGE_RECOLOR, LV_STYLE_BG_IMAGE_RECOLOR,
    };
    if (from < 0 || from >= THEME_COUNT || from == theme_id)
        return;
    for (uint32_t i = 0; i < obj->style_cnt; i++) {
        if (!obj->styles[i].is_local)
            continue;
        lv_style_selector_t sel = obj->styles[i].selector;
        for (unsigned p = 0; p < sizeof props / sizeof props[0]; p++) {
            lv_style_value_t v;
            if (lv_obj_get_local_style_prop(obj, props[p], &v, sel) != LV_STYLE_RES_FOUND)
                continue;
            uint32_t was = lv_color_to_u32(v.color) & 0xFFFFFF, now = recoloured(was, from);
            if (now != was) {
                v.color = rgb(now);
                lv_obj_set_local_style_prop(obj, props[p], v, sel);
            }
        }
    }
    uint32_t n = lv_obj_get_child_count(obj);
    for (uint32_t i = 0; i < n; i++)
        theme_recolour(lv_obj_get_child(obj, (int32_t)i), from);
}

lv_obj_t *theme_box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t bg)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(o, rgb(bg), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}

lv_obj_t *theme_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, int letter_space)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, rgb(color), 0);
    lv_obj_set_style_text_letter_space(l, letter_space, 0);
    lv_label_set_text(l, "");
    return l;
}

void theme_one_line(lv_obj_t *label, int w)
{
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_size(label, w, lv_font_get_line_height(lv_obj_get_style_text_font(label, 0)));
}

lv_obj_t *theme_icon(lv_obj_t *parent, const lv_image_dsc_t *icon, uint32_t color)
{
    lv_obj_t *o = lv_image_create(parent);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_image_recolor_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_image_recolor(o, rgb(color), 0);
    if (icon)
        lv_image_set_src(o, icon);
    return o;
}

void theme_set_icon(lv_obj_t *obj, const lv_image_dsc_t *icon, uint32_t color)
{
    if (lv_image_get_src(obj) != icon)
        lv_image_set_src(obj, icon);
    if (lv_color_to_u32(lv_obj_get_style_image_recolor(obj, 0)) != lv_color_to_u32(rgb(color)))
        lv_obj_set_style_image_recolor(obj, rgb(color), 0);
}

void theme_set_text(lv_obj_t *label, const char *text)
{
    const char *cur = lv_label_get_text(label);
    if (!cur || strcmp(cur, text) != 0)
        lv_label_set_text(label, text);
}

void theme_set_color(lv_obj_t *obj, uint32_t color)
{
    if (lv_color_to_u32(lv_obj_get_style_text_color(obj, 0)) != lv_color_to_u32(rgb(color)))
        lv_obj_set_style_text_color(obj, rgb(color), 0);
}

void theme_set_bg(lv_obj_t *obj, uint32_t color)
{
    if (lv_color_to_u32(lv_obj_get_style_bg_color(obj, 0)) != lv_color_to_u32(rgb(color)))
        lv_obj_set_style_bg_color(obj, rgb(color), 0);
}

void theme_set_border(lv_obj_t *obj, uint32_t color)
{
    if (lv_color_to_u32(lv_obj_get_style_border_color(obj, 0)) != lv_color_to_u32(rgb(color)))
        lv_obj_set_style_border_color(obj, rgb(color), 0);
}
