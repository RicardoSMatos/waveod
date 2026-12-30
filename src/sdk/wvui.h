/*
 * waveod block editors: a screen of a block's own on the pedal, for the firmware and for the editor.
 *
 * An editor is drawn with the pedal's own pieces and knows nothing of what draws them: it gets a table of functions
 * (struct wvui) and calls nothing else of the firmware's UI. Like sdk/wvfx.h this header depends on nothing, so an
 * editor's source goes into its block's module (tools/wvfx.py --pedal-editor; sdk/wvui_image.h) or into the firmware
 * (ui/block_ui.c has their list, ui/editors/ their sources). One in the firmware may take from it what is not the UI:
 * its texts in the player's language, its block's maths, the C library. One in a module has what tools/wvfx.py puts
 * there for a block, and nothing else.
 *
 * The screen: the top bar (the editor gives its title), the editor's area of WVUI_W x WVUI_H under it, and the dock
 * with what knobs 1-3 turn. An editor that is one more view of the edit screen keeps that screen's line of buttons
 * over a lower area (WVUI_PILLS). Every position is in pixels from the top left of the area, or of the thing a
 * draw or a touch function belongs to. One editor shows at a time, so the table's functions take no handle of it.
 *
 * What an editor and a firmware built at different times can count on:
 *
 *   - The table only grows: new functions go at its end, none is taken out or changes what it does. An editor says
 *     how much of the table it was built for (struct wvui_editor's `table`) and a firmware whose table is shorter
 *     does not run it: the block is then edited with its rows, as a block without an editor. Every function of the
 *     table an editor was built for is there, so an editor never looks at the table's size itself.
 *   - An editor only grows too: a new function of its own goes at the end of struct wvui_editor, and a firmware
 *     reads it only from an editor whose `size` reaches it.
 *   - The structs the two hand each other (wvui_param, wvui_input, wvui_touch) stay as they are, field for field:
 *     what is new comes as a new function, never as a new field.
 *   - A value one side does not know never reaches it as something else. To a firmware, a colour's role of a later
 *     header is the ground, a font the body's, a corner a card's, a look the value and its bar. An editor is only
 *     sent the controls and the kinds of input and of touch of the header it was built with (its `table` says
 *     which): one added later goes to the editors built since, so an editor need not guard against it.
 */
#pragma once

#include <stdint.h>

#define WVUI_ABI    1

#define WVUI_W      480                         /* the editor's area (create is told it) */
#define WVUI_H      168
#define WVUI_PILLS_H 40                         /* what the edit screen's buttons take of it (WVUI_PILLS) */
#define WVUI_GUTTER 12                          /* the screens' side gutter */
#define WVUI_GAP    6                           /* and the gap between their cards */
#define WVUI_KNOBS  3                           /* the dock's cells */

typedef struct wvui_obj wvui_obj;               /* a thing on the screen: a box or a text */
typedef struct wvui_gfx wvui_gfx;               /* what a draw function draws on */

/* A colour: 0xRRGGBB, or a role of the theme the player chose (never keep a role's RGB: the theme changes). */
#define WVUI_ROLE      0x80000000u
#define WVUI_C_NONE    (WVUI_ROLE | 0)          /* nothing: a disc with an edge only */
#define WVUI_C_BG      (WVUI_ROLE | 1)          /* the ground */
#define WVUI_C_SURFACE (WVUI_ROLE | 2)          /* what can be touched: cards, buttons */
#define WVUI_C_SUNK    (WVUI_ROLE | 3)          /* a view's ground, what is off */
#define WVUI_C_RAISED  (WVUI_ROLE | 4)          /* the chosen one of a set, marks on a surface */
#define WVUI_C_PRIMARY (WVUI_ROLE | 5)          /* text */
#define WVUI_C_SECOND  (WVUI_ROLE | 6)          /* labels */
#define WVUI_C_QUIET   (WVUI_ROLE | 7)          /* what is off or empty */
#define WVUI_C_ACCENT  (WVUI_ROLE | 8)          /* what is active */
#define WVUI_C_EDGE    (WVUI_ROLE | 9)          /* the lines of a drawing */
#define WVUI_C_PICKED  (WVUI_ROLE | 10)         /* the one of a pair that is not being set */
#define WVUI_C_DEEP    (WVUI_ROLE | 11)         /* a dark fill inside a drawing */
#define WVUI_C_BLOCK   (WVUI_ROLE | 12)         /* the colour of the block's category */
#define WVUI_C_BLOCK_DIM (WVUI_ROLE | 13)       /* ... as a ground: the chosen one of a set of the block's */
#define WVUI_C_MID     (WVUI_ROLE | 14)         /* a line that is there but off */
#define WVUI_C_FAINT   (WVUI_ROLE | 15)         /* what a drawing compares with, a drawing that is off */
#define WVUI_C_LEVEL   (WVUI_ROLE | 16)         /* a level as it is measured: a meter's */

enum wvui_font { WVUI_F_LABEL, WVUI_F_TAG, WVUI_F_BODY };       /* 14, 15 and 16 px */
enum wvui_radius { WVUI_R_NONE, WVUI_R_TILE, WVUI_R_CARD };     /* square, 8 and 12 px corners */

#define WVUI_CENTER (-32768)                    /* a text's x or y: in the middle of what it is on */
#define WVUI_KEEP   (-32767)                    /* place: as it is */

/* A parameter of the block, by its place in the block's own list (its descriptor's order). */
struct wvui_param {
    float value, min, max, step;
    float frac;                                 /* 0..1 of its range */
    char text[24];                              /* as the pedal shows it */
};

/* What the player did. Knobs 1-3 and MENU turn, MENU and EFX are pressed; EXIT leaves the editor and the other
   controls do what they do on every screen, so an editor never sees them. */
enum wvui_control { WVUI_KNOB1, WVUI_KNOB2, WVUI_KNOB3, WVUI_MENU, WVUI_EFX };
enum wvui_input_kind { WVUI_TURN, WVUI_PRESS };

struct wvui_input {
    uint8_t kind;                               /* enum wvui_input_kind */
    uint8_t control;                            /* enum wvui_control */
    int16_t delta;                              /* a turn's detents, + = clockwise */
    int16_t fast;                               /* ... with acceleration, for long ranges */
};

/* A finger on a thing (on_touch). A press that moves is a drag: WVUI_DRAG while it moves and WVUI_DRAG_END when it
   lifts, never a tap or a hold. */
enum wvui_touch_kind { WVUI_TAP, WVUI_HOLD, WVUI_DRAG, WVUI_DRAG_END };

struct wvui_touch {
    uint8_t kind;                               /* enum wvui_touch_kind */
    uint8_t first;                              /* the first WVUI_DRAG of this press */
    int16_t tag;                                /* given to on_touch */
    int16_t x, y;                               /* the finger, from the thing's top left */
    int16_t dx, dy;                             /* its movement since the press */
};

struct wvui;
typedef void (*wvui_draw_fn)(void *state, const struct wvui *ui, wvui_gfx *g, int w, int h);
typedef void (*wvui_touch_fn)(void *state, const struct wvui *ui, const struct wvui_touch *t);

struct wvui {
    uint32_t size;                              /* bytes of this table */

    /* ---- the block's parameters. param: 0 = there is one. set: to a value, in its range and steps; nudge: by
       steps, as a knob's turn moves it (an input's delta or fast). Both are edits like a knob's on the edit screen
       (scenes, the preset marked as changed). */
    int (*param)(int i, struct wvui_param *out);
    void (*set)(int i, float value);
    void (*nudge)(int i, int steps);

    /* ---- the screen. title: the top bar's, for an editor without WVUI_PILLS (note 0 = the block's name under
       it). changed: what the editor keeps of its own changed, refresh is called. */
    void (*title)(const char *title, const char *note);
    void (*changed)(void);

    /* ---- the dock: what knob `cell` (0..2) turns, three ways.
       dock: something of the editor's own, in its words, the bar at frac 0..1 (< 0: none); the editor turns it
       (input). For what is not one parameter: a choice of the editor's, a parameter picked by what is chosen.
       dock_param: the block's parameter i, as the edit screen shows one: its name, its value, what moves it (a
       pedal, a scene...). The firmware does the rest: the knob turns it (a turn the editor's input did not use), a
       drag on the card too, a hold or EXP asks what controls it. look: enum wvui_look. note: 0, or why the
       parameter does nothing as things are ("Needs Power"): shown in grey with the note. i < 0: the knob turns
       nothing, an empty card.
       dock_param_as: dock_param in the editor's words, for a block whose parameter is not always what its name
       says (a knob that is another thing in another mode of the block). The knob, the drag, the hold and EXP are
       the firmware's as with dock_param. label: its name here (0 = the parameter's); value: what it comes to (0 =
       the value as the pedal shows it); note: 0, or a word at the right of the name ("min 8 ms"), which what moves
       the parameter (a pedal, a scene) takes the place of; steps: 0 = the bar at the value's place in its range, n
       = a bar of n parts with part `at` lit (a parameter of a few named values); dead: it does nothing as things
       are, shown in grey and the note says why. */
    void (*dock)(int cell, const char *label, const char *value, float frac);
    void (*dock_param)(int cell, int i, int look, const char *note);
    void (*dock_param_as)(int cell, int i, const char *label, const char *value, const char *note, int steps,
                          int at, int dead);

    /* ---- things (parent 0 = the editor's area). Made in create, changed in refresh; a change that changes
       nothing costs nothing. A text w wide (w > 0) is one line, cut with dots; at x WVUI_CENTER it is centred. */
    wvui_obj *(*box)(wvui_obj *parent, int x, int y, int w, int h, uint32_t colour, int radius);
    wvui_obj *(*label)(wvui_obj *parent, int x, int y, int w, int font, uint32_t colour);
    void (*text)(wvui_obj *label, const char *text);
    void (*font)(wvui_obj *label, int font);
    void (*colour)(wvui_obj *o, uint32_t colour);               /* a box's fill, a text's colour */
    void (*place)(wvui_obj *o, int x, int y, int w, int h);     /* WVUI_KEEP = as it is */
    void (*show)(wvui_obj *o, int on);                          /* 0: not there, with what is on it */
    void (*ring)(wvui_obj *box, int width, uint32_t colour);    /* an edge inside the box */
    void (*on_draw)(wvui_obj *box, wvui_draw_fn fn);            /* fn draws over the box, each time it is drawn */
    void (*on_touch)(wvui_obj *box, wvui_touch_fn fn, int tag); /* the box takes the finger */
    void (*redraw)(wvui_obj *box);                              /* what its draw function shows changed */

    /* ---- texts */
    int (*text_width)(const char *text, int font);
    int (*line_height)(int font);
    int (*format)(char *out, unsigned size, const char *fmt, ...);      /* printf's %d %u %s %c %x */

    /* ---- drawing, inside a draw function only. disc: fill and edge (WVUI_C_NONE = without). line: w wide with
       round ends. curve: n heights joined by a line, spread over `width` from x. word: a text centred in the w
       pixels from x, its top at y. fill: a filled box with round corners (radius 0: square). columns: a trace of
       something measured over time, n columns side by side from x, each `w` wide and v[i] pixels high (0: none),
       standing on the line y (down 0) or hanging from it (down 1). */
    void (*disc)(wvui_gfx *g, int cx, int cy, int r, uint32_t fill, uint32_t edge, int edge_w);
    void (*line)(wvui_gfx *g, int x1, int y1, int x2, int y2, int w, uint32_t colour);
    void (*curve)(wvui_gfx *g, int x, const int16_t *y, int n, int width, int w, uint32_t colour);
    void (*word)(wvui_gfx *g, int x, int y, int w, const char *text, int font, uint32_t colour);
    void (*fill)(wvui_gfx *g, int x, int y, int w, int h, int radius, uint32_t colour);
    void (*columns)(wvui_gfx *g, int x, int y, const uint8_t *v, int n, int w, int down, uint32_t colour);

    /* ---- the block as it runs, for an editor's `live`.
       status: what the block shows of itself (sdk/wvfx.h: a block's status): up to `size` bytes into out; how
       many, 0 = it gives none (a block built without one, a slot that does not run). What the bytes are is between
       the block and its editor.
       tempo: the tempo the blocks follow, in beats a minute (40..300): the preset's, or the pedal's own when that
       is on. A block is told it as the ms of a beat, 60000 / tempo whole. It changes with nothing told to the
       editor (a tap, a clock): one that draws it looks again in its `live`. */
    int (*status)(void *out, int size);
    int (*tempo)(void);
};

enum wvui_look {
    WVUI_VALUE,                                 /* the value and its bar */
    WVUI_OPTIONS,                               /* a parameter with a few named values: all of them side by side,
                                                   the chosen one lit, a tap chooses (more than five: WVUI_VALUE) */
};

/*
 * An editor. Its state is `state_size` bytes the firmware keeps for it, zeroed when the editor is opened on another
 * block: no statics of its own that change, like a block.
 *
 *   abi, size, table   what it was built with: WVUI_EDITOR says the three. A firmware runs an editor of its own
 *            WVUI_ABI whose `table` is no more than its own table's size (the top of this file).
 *   flags    WVUI_PILLS: the edit screen's line of buttons stays over the area (on / off, the effect, the star,
 *            the editor's own button lit: a tap on it or EXIT goes back to the rows, Spectrum), and its title in
 *            the top bar; the area is WVUI_PILLS_H lower. EFX and CTRL do what they do on the edit screen unless
 *            the editor's input uses them.
 *   create   make its things in the area of w x h. Called again on the same state when the screen is built again
 *            (the language or the theme changed): what it keeps of the things it made is stale then, the rest it
 *            may keep.
 *   open     optional: opened from the edit screen, whose active row starts at the block's parameter `param`
 *            (< 0 or past its last: a row of other parameters). After create, before refresh.
 *   refresh  something changed (a parameter, the preset, the scene, ui->changed): show it.
 *   input    a control; 1 = used.
 *   live     optional: called about twenty times a second while the editor shows, for what moves on its own (the
 *            block's status). It is not a refresh: it looks, and draws only what is no longer as it drew it.
 *
 * Written with its fields named:
 *
 *     const struct wvui_editor my_editor = {
 *         WVUI_EDITOR, .state_size = sizeof(struct my_ui), .flags = WVUI_PILLS,
 *         .create = create, .refresh = refresh, .input = input,
 *     };
 */
#define WVUI_PILLS 1u

struct wvui_editor {
    uint32_t abi;                               /* WVUI_ABI */
    uint32_t size;                              /* bytes of this struct, as the editor was built */
    uint32_t table;                             /* bytes of the table (struct wvui) it was built for */
    uint32_t state_size;
    uint32_t flags;
    void (*create)(void *state, const struct wvui *ui, int w, int h);
    void (*open)(void *state, const struct wvui *ui, int param);
    void (*refresh)(void *state, const struct wvui *ui);
    int (*input)(void *state, const struct wvui *ui, const struct wvui_input *in);
    void (*live)(void *state, const struct wvui *ui);
};

#define WVUI_EDITOR .abi = WVUI_ABI, .size = sizeof(struct wvui_editor), .table = sizeof(struct wvui)

/*
 * An editor and its block, by the block's id (sdk/wvfx.h): how the firmware knows an editor that is not in its own
 * list (ui/block_ui.c). `name` is the word on the edit screen's button that opens it. A source given to the
 * firmware's build as one more editor (docs/blocks.md), or to its block's module, defines one, named WVUI_ENTRY:
 *
 *     const struct wvui_entry WVUI_ENTRY = { MY_BLOCK_ID, "Path", &my_editor };
 */
struct wvui_entry {
    uint32_t id;
    const char *name;
    const struct wvui_editor *editor;
};
