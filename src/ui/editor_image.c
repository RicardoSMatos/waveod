#include "ui/editor_image.h"
#include "fw/bytes.h"
#include "fw/crc32.h"
#include "sdk/wvui.h"
#include "sdk/wvui_image.h"
#include "platform/sdram_code.h"           /* main-loop code: SDRAM, not ITCM */

/* struct wvui_editor and struct wvui_entry as the pedal has them (4-byte pointers: this also runs on a PC) */
enum { E_ABI = 0, E_SIZE = 4, E_TABLE = 8, E_STATE = 12, E_CREATE = 20, E_OPEN = 24, E_REFRESH = 28, E_INPUT = 32,
       E_LIVE = 36, E_LEAST = 40 };
enum { N_ID = 0, N_NAME = 4, N_EDITOR = 8, N_SIZE = 12 };

static const char section[] = WVUI_SECTION;

/* the module's section with an editor: its bytes, 0 = none */
static const uint8_t *section_of(const uint8_t *elf, uint32_t size, uint32_t *bytes)
{
    if (!elf || size < 52 || rd32(elf) != 0x464c457fu)
        return 0;
    const uint32_t shoff = rd32(elf + 32), shnum = rd16(elf + 48), shstr = rd16(elf + 50);
    if (rd16(elf + 46) != 40 || shoff > size || shnum * 40u > size - shoff || shstr >= shnum)
        return 0;
    const uint8_t *names = elf + shoff + 40u * shstr;
    const uint32_t noff = rd32(names + 16), nsize = rd32(names + 20);
    if (noff > size || nsize > size - noff)
        return 0;
    for (uint32_t i = 0; i < shnum; i++) {
        const uint8_t *h = elf + shoff + 40u * i;
        const uint32_t name = rd32(h), off = rd32(h + 16), n = rd32(h + 20);
        if (rd32(h + 4) != 1u || rd32(h + 8) != 0 || name > nsize || nsize - name < sizeof section ||
            memcmp(elf + noff + name, section, sizeof section) != 0)
            continue;
        if (off > size || n > size - off)
            return 0;
        *bytes = n;
        return elf + off;
    }
    return 0;
}

/* `n` bytes at offset `at` of the image, after its header */
static int inside(const struct editor_image *im, uint32_t at, uint32_t n)
{
    return at >= sizeof(struct wvui_image) && at <= im->size && n <= im->size - at;
}

/* a function's address: Thumb code of the image; or none, when it may be left out */
static int function(const struct editor_image *im, uint32_t at, int needed)
{
    return at ? (at & 1u) && inside(im, at & ~1u, 2) : !needed;
}

int editor_image_find(const uint8_t *elf, uint32_t elf_size, uint32_t id, uint32_t table, struct editor_image *out)
{
    uint32_t bytes = 0;
    const uint8_t *p = section_of(elf, elf_size, &bytes);
    if (!p || bytes < sizeof(struct wvui_image) || rd32(p) != WVUI_IMAGE_MAGIC || rd32(p + 4) != WVUI_IMAGE_FORMAT)
        return 0;
    struct editor_image im = { .data = p, .size = rd32(p + 8), .nfix = rd32(p + 16), .crc = rd32(p + 20) };
    if (im.size > bytes || im.size > WVUI_IMAGE_MAX || (im.size & 3u) || im.size < sizeof(struct wvui_image) ||
        im.nfix > im.size / 4u || im.nfix * 4u > bytes - im.size)
        return 0;
    im.fix = p + im.size;

    const uint32_t entry = rd32(p + 12);
    if ((entry & 3u) || !inside(&im, entry, N_SIZE) || rd32(p + entry + N_ID) != id)
        return 0;
    const uint32_t name = rd32(p + entry + N_NAME), ed = rd32(p + entry + N_EDITOR);
    if (!inside(&im, name, 2) || !p[name] || (ed & 3u) || !inside(&im, ed, E_LEAST))
        return 0;
    uint32_t end = name;
    while (end < im.size && end - name < WVUI_NAME_MAX && p[end])
        end++;
    if (end == im.size || p[end])
        return 0;

    /* what ui/editors/editors.h asks of the firmware's own (editor_runs) */
    const uint8_t *e = p + ed;
    if (rd32(e + E_ABI) != WVUI_ABI || rd32(e + E_SIZE) < E_LEAST || rd32(e + E_TABLE) < 4 || rd32(e + E_TABLE) > table ||
        rd32(e + E_STATE) > WVUI_STATE_MAX)
        return 0;
    if (!function(&im, rd32(e + E_CREATE), 1) || !function(&im, rd32(e + E_OPEN), 0) ||
        !function(&im, rd32(e + E_REFRESH), 1) || !function(&im, rd32(e + E_INPUT), 1) ||
        !function(&im, rd32(e + E_LIVE), 0))
        return 0;
    im.editor = ed;
    im.state_size = rd32(e + E_STATE);
    im.name = (const char *)p + name;
    *out = im;
    return 1;
}

int editor_image_load(const struct editor_image *im, uint8_t *to, uint32_t at)
{
    const uint32_t head = sizeof(struct wvui_image);
    if (crc32(0, im->data + head, im->size - head + 4u * im->nfix) != im->crc)
        return -1;
    memcpy(to, im->data, im->size);
    uint32_t next = head;                       /* rising: no word is set twice */
    for (uint32_t i = 0; i < im->nfix; i++) {
        const uint32_t w = rd32(im->fix + 4u * i);
        if (w < next || (w & 3u) || !inside(im, w, 4))
            return -1;
        const uint32_t v = rd32(to + w);
        if (v > im->size)                       /* (one past the end is an address too: a table's end) */
            return -1;
        put32le(to + w, v + at);
        next = w + 4u;
    }
    return 0;
}