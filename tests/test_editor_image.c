/*
 * The editor a block's module carries (ui/editor_image.c, sdk/wvui_image.h): found in the module's ELF, checked, copied
 * and its addresses set. What must hold:
 *
 *   - an image as tools/wvfx.py makes it is found, and loads with every address it lists moved, and nothing else;
 *   - one for another block, for a later firmware's table, or damaged anywhere is not run: refused where it is looked at
 *     or, for its bytes and its list, when it is loaded;
 *   - nothing outside the module's bytes is read, whatever they say: every header word and every cut is tried, with the
 *     module at the end of what may be read (test builds stop at an access out of bounds of an array).
 */
#include "fw/bytes.h"
#include "fw/crc32.h"
#include "sdk/wvui.h"
#include "sdk/wvui_image.h"
#include "test.h"
#include "ui/editor_image.h"
#include <stdlib.h>
#include <string.h>

#define ID 0x57017e00u
#define TABLE 124u                              /* struct wvui on the pedal */
#define IMAGE 128u
#define FIXES 6u
#define AT 0x81EF8000u

/* where things are in the image made here */
enum { CODE = 24, ENTRY = 56, EDITOR = 68, NAME = 108, AFTER = 116 };
static const uint32_t fixes[FIXES] = { ENTRY + 4, ENTRY + 8, EDITOR + 20, EDITOR + 28, EDITOR + 32, AFTER };

static void seal(uint8_t *im)
{
    put32le(im + 20, crc32(0, im + 24, IMAGE - 24 + 4 * FIXES));
}

static void make_image(uint8_t *im)
{
    memset(im, 0, IMAGE + 4 * FIXES);
    put32le(im, WVUI_IMAGE_MAGIC);
    put32le(im + 4, WVUI_IMAGE_FORMAT);
    put32le(im + 8, IMAGE);
    put32le(im + 12, ENTRY);
    put32le(im + 16, FIXES);
    for (int i = CODE; i < ENTRY; i++)
        im[i] = (uint8_t)(i * 7);
    put32le(im + ENTRY, ID);
    put32le(im + ENTRY + 4, NAME);
    put32le(im + ENTRY + 8, EDITOR);
    put32le(im + EDITOR, WVUI_ABI);
    put32le(im + EDITOR + 4, 40);
    put32le(im + EDITOR + 8, TABLE);
    put32le(im + EDITOR + 12, 100);             /* its state */
    put32le(im + EDITOR + 20, CODE | 1);        /* create */
    put32le(im + EDITOR + 28, (CODE + 8) | 1);  /* refresh */
    put32le(im + EDITOR + 32, (CODE + 16) | 1); /* input */
    memcpy(im + NAME, "Bar", 4);
    put32le(im + AFTER, IMAGE);                 /* the end of a table: one past the image */
    for (uint32_t i = 0; i < FIXES; i++)
        put32le(im + IMAGE + 4 * i, fixes[i]);
    seal(im);
}

/* an ELF with nothing but the names and the section: 52 bytes of header, the image, the names, 3 section headers */
#define NAMES_AT (52u + IMAGE + 4 * FIXES)
#define HEADERS_AT (NAMES_AT + 20u)
#define ELF_SIZE (HEADERS_AT + 3 * 40u)
static const char names[20] = "\0.shstrtab\0.wvui\0";

static void make_elf(uint8_t *e, const uint8_t *im)
{
    memset(e, 0, ELF_SIZE);
    memcpy(e, "\x7f" "ELF\1\1\1", 7);
    put32le(e + 32, HEADERS_AT);
    put16le(e + 46, 40);
    put16le(e + 48, 3);
    put16le(e + 50, 2);
    memcpy(e + 52, im, IMAGE + 4 * FIXES);
    memcpy(e + NAMES_AT, names, sizeof names);
    uint8_t *h = e + HEADERS_AT + 40;
    put32le(h, 11);
    put32le(h + 4, 1);
    put32le(h + 16, 52);
    put32le(h + 20, IMAGE + 4 * FIXES);
    h += 40;
    put32le(h, 1);
    put32le(h + 4, 3);
    put32le(h + 16, NAMES_AT);
    put32le(h + 20, sizeof names);
}

static uint8_t elf[ELF_SIZE], ram[WVUI_IMAGE_MAX];

static int found(struct editor_image *im)
{
    return editor_image_find(elf, sizeof elf, ID, TABLE, im);
}

/* word `at` of the image set to v, sealed again: found and loaded? */
static int runs_with(uint32_t at, uint32_t v)
{
    uint8_t im[IMAGE + 4 * FIXES];
    struct editor_image e;
    make_image(im);
    put32le(im + at, v);
    seal(im);
    make_elf(elf, im);
    return found(&e) && editor_image_load(&e, ram, AT) == 0;
}

void test_editor_image(void)
{
    uint8_t im[IMAGE + 4 * FIXES];
    struct editor_image e;
    make_image(im);
    make_elf(elf, im);
    CHECK(found(&e) && e.size == IMAGE && e.nfix == FIXES && e.editor == EDITOR && e.state_size == 100 &&
          strcmp(e.name, "Bar") == 0, "editor image: found\n");
    CHECK(editor_image_load(&e, ram, AT) == 0, "editor image: loaded\n");
    int same = 1;
    for (uint32_t w = 24, f = 0; w < IMAGE; w += 4) {
        uint32_t want = rd32(im + w);
        if (f < FIXES && fixes[f] == w)
            want += AT, f++;
        same &= rd32(ram + w) == want;
    }
    CHECK(same, "editor image: the addresses listed are moved, and nothing else\n");
    CHECK(rd32(ram + EDITOR + 24) == 0 && rd32(ram + EDITOR + 36) == 0, "editor image: no open, no live: still none\n");

    CHECK(!editor_image_find(elf, sizeof elf, ID + 1, TABLE, &e), "editor image: another block's is not taken\n");
    CHECK(!editor_image_find(elf, sizeof elf, ID, TABLE - 4, &e), "editor image: nor one for a longer table\n");
    CHECK(editor_image_find(elf, sizeof elf, ID, TABLE + 4, &e), "editor image: a longer table runs it\n");
    CHECK(!editor_image_find(0, 0, ID, TABLE, &e), "editor image: no module\n");

    CHECK(runs_with(CODE, 5), "editor image: (another constant is as good)\n");
    static const struct { uint32_t at, v; const char *what; } bad[] = {
        { 0, 0, "no magic" }, { 4, 2, "a later format" }, { 8, IMAGE + 4, "a size with the list in it" },
        { 8, IMAGE - 2, "a size that is no multiple of 4" }, { 8, 20, "a size under its header" },
        { 8, 0xfffffffcu, "a size past everything" }, { 12, 0, "its entry in the header" }, { 12, ENTRY + 2, "an odd entry" },
        { 12, IMAGE - 8, "an entry cut" }, { 12, 0xfffffff0u, "an entry far away" }, { 16, FIXES + 1, "a longer list" },
        { 16, 0x40000000u, "a list whose size wraps" }, { ENTRY + 4, 0, "no name" }, { ENTRY + 4, IMAGE, "a name past the end" },
        { ENTRY + 4, NAME + 3, "an empty name" }, { ENTRY + 8, 0, "no editor" }, { ENTRY + 8, IMAGE - 36, "an editor cut" },
        { ENTRY + 8, EDITOR + 1, "an odd editor" }, { EDITOR, WVUI_ABI + 1, "another WVUI_ABI" },
        { EDITOR + 4, 36, "an editor without live's place" }, { EDITOR + 8, 0, "no table" },
        { EDITOR + 12, WVUI_STATE_MAX + 1, "a state too large" }, { EDITOR + 20, 0, "no create" },
        { EDITOR + 20, CODE, "create that is not Thumb" }, { EDITOR + 28, 0, "no refresh" },
        { EDITOR + 28, IMAGE | 1, "refresh past the end" }, { EDITOR + 32, 1, "input in the header" },
        { EDITOR + 24, 0x1001, "open past the end" }, { EDITOR + 36, CODE + 2, "live that is not Thumb" },
        { IMAGE, 20, "an address in the header" }, { IMAGE, ENTRY + 5, "an address at no multiple of 4" },
        { IMAGE + 4, ENTRY + 4, "an address twice" }, { IMAGE + 20, IMAGE, "an address past the end" },
        { IMAGE + 20, 0xfffffffcu, "an address far away" }, { AFTER, IMAGE + 1, "an address of nothing" },
    };
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++)
        CHECK(!runs_with(bad[i].at, bad[i].v), "editor image: %s is refused\n", bad[i].what);

    make_image(im);
    memset(im + NAME, 'x', IMAGE - NAME);       /* a name without its end: over the last words, so its list shorter */
    seal(im);
    make_elf(elf, im);
    CHECK(!found(&e), "editor image: a name without an end is refused\n");

    make_image(im);
    int whole = 1;
    for (uint32_t i = 24; i < sizeof im; i++) { /* a byte changed anywhere after the header: never run */
        make_elf(elf, im);
        elf[52 + i] ^= 0x10;
        whole &= !(found(&e) && editor_image_load(&e, ram, AT) == 0);
    }
    CHECK(whole, "editor image: a byte changed anywhere is noticed\n");

    /* the module cut anywhere, and every word of its headers wild: nothing past its end is read (the copy is exactly as
       long as it says, so a checked heap would tell) */
    int fine = 1;
    for (uint32_t n = 0; n < ELF_SIZE; n++) {
        uint8_t *cut = malloc(n ? n : 1);
        make_elf(elf, im);
        memcpy(cut, elf, n);
        fine &= !editor_image_find(cut, n, ID, TABLE, &e);
        free(cut);
    }
    CHECK(fine, "editor image: a module cut anywhere has none\n");
    static const uint32_t wild[] = { 0, 1, 19, 0x7fffffffu, 0x80000000u, 0xfffffff0u, 0xffffffffu, ELF_SIZE - 1, ELF_SIZE };
    unsigned taken = 0;
    for (uint32_t at = 0; at + 4 <= ELF_SIZE; at += 2) {
        if (at == 52)                           /* the image's own words were tried above */
            at = NAMES_AT;
        for (unsigned k = 0; k < sizeof wild / sizeof wild[0]; k++) {
            uint8_t *copy = malloc(ELF_SIZE);
            make_elf(copy, im);
            put32le(copy + at, wild[k]);
            taken += editor_image_find(copy, ELF_SIZE, ID, TABLE, &e) && editor_image_load(&e, ram, AT) == 0;
            free(copy);
        }
    }
    CHECK(taken > 0, "editor image: (words that say nothing of it may be anything)\n");
}