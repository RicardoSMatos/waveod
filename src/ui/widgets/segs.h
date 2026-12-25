/*
 * Segments (the rounded style, ui/theme.h): a row of choices in one rounded box, the chosen ones on a lighter
 * ground (the chain screen's signal path and a row end's choices, the modulators' types, the top bar's 1-4). Laid
 * out by the caller: sized to their texts and right-aligned, or sharing a given width equally. The MENU knob's
 * cursor on the row is a white ring around the box.
 */
#pragma once

#include "ui/gesture.h"

#define SEGS_MAX 5

struct segs {
    lv_obj_t *box, *seg[SEGS_MAX], *text[SEGS_MAX];
    lv_obj_t *ring;                 /* 0 unless segs_ringed */
    const lv_font_t *font;
    uint32_t ground;                /* the box's and the unchosen segments' ground */
    uint32_t tint;                  /* segs_tint: the chosen ones' ground */
    int8_t cursor;                  /* segs_cursor's segment, -1 none, -2 never called (no borders) */
    uint8_t lit;                    /* the chosen ones, as last laid out */
    uint8_t tinted;
};

/* The box at y, h high (the segments 4 px less, inside it), hidden until shown; a tap on segment i calls fn with
   tag i. */
void segs_create(struct segs *g, lv_obj_t *parent, int y, int h, const lv_font_t *font, gesture_handler fn);

/* n segments sized to their texts plus `pad` px each side, the box ending at `right`; those in `lit` (bit i)
   chosen, those in `quiet` greyed (a modulator that is off). Returns the box's left edge. */
int segs_lay(struct segs *g, const char *const *texts, int n, unsigned lit, unsigned quiet, int right, int pad);

/* n segments sharing the box from x, w wide, equally. */
void segs_fill(struct segs *g, const char *const *texts, int n, unsigned lit, unsigned quiet, int x, int w);

/* The width segs_lay gives n texts with `pad`. */
int segs_width(const struct segs *g, const char *const *texts, int n, int pad);

void segs_show(struct segs *g, int on);

/* The box's ground (C_SURFACE unless set; on a card: C_BG), for the box and the unchosen segments. */
void segs_ground(struct segs *g, uint32_t color);

/* The chosen ones on `color` (a block's), their text in the ground's colour; on = 0: as created, the theme's
   lighter ground. Before segs_fill / segs_lay. */
void segs_tint(struct segs *g, int on, uint32_t color);

/* A row the MENU cursor goes over: after segs_create, the ring (hidden); segs_ring shows it. */
void segs_ringed(struct segs *g);
void segs_ring(struct segs *g, int on);

/* A row whose segments the MENU cursor goes over one by one: a white ring on segment i, -1 none (call it after
   segs_fill / segs_lay). */
void segs_cursor(struct segs *g, int i);
