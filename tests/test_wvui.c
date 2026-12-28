/*
 * What an editor and a firmware built at different times count on (sdk/wvui.h): the parts of the editors' interface
 * that cannot be changed once an editor lives outside the firmware's build. What must not move:
 *
 *   - the table is its size and then functions only, in the order it has: a new one goes at its end (and this
 *     test's count with it), none is taken out or moved;
 *   - an editor says how much of the table it was built for, and a firmware with less does not run it; one with
 *     more does;
 *   - an editor only grows too: one with more functions than this firmware knows runs, one with fewer than every
 *     editor has does not;
 *   - the structs the two hand each other are as they are, byte for byte.
 */
#include "test.h"
#include "ui/editors/editors.h"
#include <stddef.h>

#define TABLE_FUNCTIONS 30
#define FN sizeof(void (*)(void))

/* the place of a function in the table, counted in functions after its size */
#define AT(fn) ((offsetof(struct wvui, fn) - offsetof(struct wvui, param)) / FN)

static void f_create(void *state, const struct wvui *ui, int w, int h) { (void)state; (void)ui; (void)w; (void)h; }
static void f_refresh(void *state, const struct wvui *ui) { (void)state; (void)ui; }
static int f_input(void *state, const struct wvui *ui, const struct wvui_input *in)
{
    (void)state; (void)ui; (void)in;
    return 0;
}

static struct wvui_editor good(void)
{
    const struct wvui_editor e = { WVUI_EDITOR, .state_size = 16, .create = f_create, .refresh = f_refresh,
                                   .input = f_input };
    return e;
}

static void test_table(void)
{
    CHECK(offsetof(struct wvui, size) == 0 && offsetof(struct wvui, param) == FN,
          "wvui: the table starts with its size, then its functions (param at %u)\n",
          (unsigned)offsetof(struct wvui, param));
    CHECK(sizeof(struct wvui) == FN * (1 + TABLE_FUNCTIONS),
          "wvui: the table has %u functions (%u bytes): one more goes at its end, none is taken out\n",
          (unsigned)TABLE_FUNCTIONS, (unsigned)sizeof(struct wvui));
    /* the order, by what each group ends with */
    CHECK(AT(param) == 0 && AT(nudge) == 2, "wvui: the parameters first\n");
    CHECK(AT(title) == 3 && AT(changed) == 4, "wvui: then the screen\n");
    CHECK(AT(dock) == 5 && AT(dock_param) == 6 && AT(dock_param_as) == 7, "wvui: then the dock\n");
    CHECK(AT(box) == 8 && AT(label) == 9 && AT(text) == 10 && AT(font) == 11 && AT(colour) == 12 &&
          AT(place) == 13 && AT(show) == 14 && AT(ring) == 15 && AT(on_draw) == 16 && AT(on_touch) == 17 &&
          AT(redraw) == 18, "wvui: then the things\n");
    CHECK(AT(text_width) == 19 && AT(line_height) == 20 && AT(format) == 21, "wvui: then the texts\n");
    CHECK(AT(disc) == 22 && AT(line) == 23 && AT(curve) == 24 && AT(word) == 25 && AT(fill) == 26 &&
          AT(columns) == 27, "wvui: then the drawing\n");
    CHECK(AT(status) == 28 && AT(tempo) == 29, "wvui: then the block as it runs\n");
}

static void test_structs(void)
{
    CHECK(sizeof(struct wvui_param) == 44 && offsetof(struct wvui_param, frac) == 16 &&
          offsetof(struct wvui_param, text) == 20, "wvui: a parameter is as it is (%u bytes)\n",
          (unsigned)sizeof(struct wvui_param));
    CHECK(sizeof(struct wvui_input) == 6 && offsetof(struct wvui_input, delta) == 2 &&
          offsetof(struct wvui_input, fast) == 4, "wvui: an input is as it is (%u bytes)\n",
          (unsigned)sizeof(struct wvui_input));
    CHECK(sizeof(struct wvui_touch) == 12 && offsetof(struct wvui_touch, tag) == 2 &&
          offsetof(struct wvui_touch, x) == 4 && offsetof(struct wvui_touch, dx) == 8,
          "wvui: a touch is as it is (%u bytes)\n", (unsigned)sizeof(struct wvui_touch));
    CHECK(offsetof(struct wvui_editor, abi) == 0 && offsetof(struct wvui_editor, size) == 4 &&
          offsetof(struct wvui_editor, table) == 8 && offsetof(struct wvui_editor, state_size) == 12 &&
          offsetof(struct wvui_editor, flags) == 16, "wvui: an editor starts with what it was built with\n");
    CHECK(offsetof(struct wvui_editor, open) == offsetof(struct wvui_editor, create) + FN &&
          offsetof(struct wvui_editor, refresh) == offsetof(struct wvui_editor, create) + 2 * FN &&
          offsetof(struct wvui_editor, input) == offsetof(struct wvui_editor, create) + 3 * FN &&
          offsetof(struct wvui_editor, live) == offsetof(struct wvui_editor, create) + 4 * FN,
          "wvui: an editor's five functions in their order\n");
    CHECK(WVUI_C_LEVEL == (WVUI_ROLE | 16) && WVUI_F_BODY == 2 && WVUI_R_CARD == 2 && WVUI_OPTIONS == 1 &&
          WVUI_EFX == 4 && WVUI_PRESS == 1 && WVUI_DRAG_END == 3, "wvui: the names keep their numbers\n");
}

static void test_runs(void)
{
    const uint32_t table = sizeof(struct wvui);
    struct wvui_editor e = good();
    CHECK(e.abi == WVUI_ABI && e.size == sizeof e && e.table == table, "wvui: WVUI_EDITOR says what it was built with\n");
    CHECK(editor_runs(&e, table), "wvui: an editor built with this table runs\n");
    CHECK(editor_runs(&e, table + 3 * FN), "wvui: ... and on a later firmware, whose table has more\n");
    CHECK(!editor_runs(&e, table - FN), "wvui: ... not on an earlier one, whose table ends before the editor's\n");
    CHECK(!editor_runs(&e, 0), "wvui: no table, no editor\n");

    e = good();
    e.table = table - FN;                       /* built before the table's last function */
    CHECK(editor_runs(&e, table) && editor_runs(&e, table - FN) && !editor_runs(&e, table - 2 * FN),
          "wvui: an earlier editor runs on every firmware whose table reaches its own\n");
    e.table = 0;
    CHECK(!editor_runs(&e, table), "wvui: an editor that says nothing of its table does not run\n");

    e = good();
    e.abi = WVUI_ABI + 1;
    CHECK(!editor_runs(&e, table), "wvui: another ABI does not run\n");

    e = good();
    e.size += 2 * FN;                           /* a later editor: functions this firmware does not know */
    CHECK(editor_runs(&e, table), "wvui: an editor with more functions than this firmware reads runs\n");
    e.size = (uint32_t)offsetof(struct wvui_editor, live);      /* ... one cut short of what every editor has */
    CHECK(!editor_runs(&e, table), "wvui: an editor shorter than its five functions does not run\n");
    e.size = 0;
    CHECK(!editor_runs(&e, table), "wvui: an editor that says nothing of its size does not run\n");

    e = good();
    e.create = 0;
    CHECK(!editor_runs(&e, table), "wvui: without create, no editor\n");
    e = good();
    e.refresh = 0;
    CHECK(!editor_runs(&e, table), "wvui: without refresh, no editor\n");
    e = good();
    e.input = 0;
    CHECK(!editor_runs(&e, table), "wvui: without input, no editor\n");
    e = good();
    CHECK(e.open == 0 && e.live == 0 && editor_runs(&e, table), "wvui: open and live are the editor's choice\n");
}

void test_wvui(void)
{
    test_table();
    test_structs();
    test_runs();
}
