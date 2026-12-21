#include "fw/fw_update.h"
#include "fw/bytes.h"
#include "fw/crc32.h"
#include "fw/flash_map.h"
#include "platform/flash.h"
#include "platform/sdram.h"
#include <string.h>
#include "platform/sdram_code.h"           /* main-loop code: SDRAM, not ITCM */

/* what an operation takes on the pedal, ms (W25Q64JV, measured): the plan's choices and the progress */
#define MS_BLOCK        270u
#define MS_SECTOR       62u
#define MS_PROGRAM      7u                  /* a whole sector */
#define MS_MARK         1u
#define MS_CHECK(size)  ((size) / 13600u + 1u)      /* the CRC-32 of the memory map: 13.6 MB/s */

/* a sector of the plan: what is still to do with it */
#define P_PROGRAM       0x01u
#define P_ERASE         0x02u               /* its 4 KB first */
#define P_BLOCK         0x04u               /* the 64 KB block it starts first */
#define P_TODO          0x07u
#define P_TRIES         0x30u               /* second and third tries so far */
#define TRIES           2u

#define HEADER          0x28u               /* mark, version, the two images' (flash address, size, load address) */
#define ITCM_MAX        0x80000u
#define SDRAM_BASE      0x80000000u
#define SDRAM_MAX       0x2000000u

/* each section's part of the flash; the bootloader (below FLASH_APP) and the data areas are in none */
static const struct {
    uint32_t base, limit;
} parts[FWU_SECTIONS] = {
    [FWU_MCU]  = { FLASH_APP, FLASH_WV_LIBRARY },
    [FWU_DSP]  = { FLASH_LIBRARY, FLASH_LIBRARY + FLASH_LIBRARY_MAX },
    [FWU_IR]   = { FLASH_IR_LIBRARY, FLASH_IR_LIBRARY + FLASH_IR_LIBRARY_MAX },   /* never the Clone slots past it */
    [FWU_BANK] = { FLASH_FACTORY_BANK, FLASH_LIBRARY },
};

_Static_assert(FLASH_APP % FWU_BLOCK == 0 && FLASH_LIBRARY % FWU_BLOCK == 0 && FLASH_IR_LIBRARY % FWU_BLOCK == 0 &&
               FLASH_FACTORY_BANK % FWU_BLOCK == 0, "the parts start on a 64 KB block");
_Static_assert((FLASH_WV_LIBRARY - FLASH_APP + FLASH_LIBRARY_MAX + FLASH_IR_LIBRARY_MAX +
                FLASH_LIBRARY - FLASH_FACTORY_BANK) / FWU_SECTOR == FWU_MAX_SECTORS, "FWU_MAX_SECTORS");
_Static_assert(FLASH_LIBRARY + FLASH_LIBRARY_MAX == FLASH_IR_LIBRARY, "the effect library ends at the IRs");
_Static_assert(FLASH_IR_LIBRARY + FLASH_IR_LIBRARY_MAX + FLASH_SECTOR_SIZE == FLASH_CLONE_EXT &&
               FLASH_CLONE_EXT == FLASH_WRITABLE_START && FLASH_CLONE_EXT + FLASH_CLONE_EXT_SIZE <= FLASH_USER_IR_FS,
               "one sector between the IRs and the Clone slots (the bootloader's last packet reaches it)");

enum { PH_UNMARK, PH_SECTORS, PH_CHECK, PH_MARK };

static struct {
    uint8_t state, error, section, have;
    uint8_t phase, unmark;
    uint32_t offset;
    uint32_t size[FWU_SECTIONS], crc[FWU_SECTIONS], got[FWU_SECTIONS];
    uint8_t *img[FWU_SECTIONS];             /* the section in RAM (not where the flash holds it) */
    uint32_t at;                            /* PH_SECTORS: the plan's sector, PH_CHECK: the section */
    uint32_t done, total, sectors, block_erases, sector_erases, programs, retries;
    uint8_t first[FWU_SECTOR];              /* the application's first sector as it is written: without the mark */
    uint8_t plan[FWU_MAX_SECTORS];          /* P_*, the parts one after the other */
} fu SDRAM_BSS;

static uint32_t part_sectors(int s)
{
    return (parts[s].limit - parts[s].base) / FWU_SECTOR;
}

static uint32_t sectors_of(int s)
{
    return (fu.size[s] + FWU_SECTOR - 1) / FWU_SECTOR;
}

static int has(int s)
{
    return fu.have >> s & 1;
}

static int blank(const uint8_t *p, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
        if (p[i] != 0xff)
            return 0;
    return 1;
}

static int marked(void)
{
    const uint8_t *p = flash_ptr(FLASH_APP, 8);
    return p && rd32(p) == FWU_MARK && rd32(p + 4) == 0xffffffffu;
}

/* The section as the flash holds it. The application's mark is not part of the file: FF there. */
static uint32_t flash_crc(int s)
{
    const uint8_t *p = flash_ptr(parts[s].base, fu.size[s]);
    if (!p)
        return ~fu.crc[s];
    if (s == FWU_MCU && marked()) {
        static const uint8_t ff[4] = { 0xff, 0xff, 0xff, 0xff };
        return crc32(crc32(0, ff, 4), p + 4, fu.size[s] - 4);
    }
    return crc32(0, p, fu.size[s]);
}

/* sector `i` of section `s` as it is written, *n bytes of it */
static const uint8_t *content(int s, uint32_t i, uint32_t *n)
{
    uint32_t left = fu.size[s] - i * FWU_SECTOR;
    *n = left < FWU_SECTOR ? left : FWU_SECTOR;
    return s == FWU_MCU && i == 0 ? fu.first : fu.img[s] + i * FWU_SECTOR;
}

static int refuse(int error)
{
    fu.error = (uint8_t)error;
    return error;
}

static int fail(int error, int s, uint32_t offset)
{
    fu.state = FWU_FAILED;
    fu.error = (uint8_t)error;
    fu.section = (uint8_t)s;
    fu.offset = offset;
    return error;
}

void fwu_part(int s, uint32_t *base, uint32_t *limit)
{
    *base = parts[s].base;
    *limit = parts[s].limit;
}

int fwu_reset(void)
{
    if (fu.state == FWU_WRITING)
        return -1;
    memset(&fu, 0, sizeof fu);
    return 0;
}

int fwu_begin(uint8_t *ram, uint32_t room, const uint32_t size[FWU_SECTIONS], const uint32_t crc[FWU_SECTIONS])
{
    if (fu.state == FWU_WRITING)
        return refuse(FWU_E_STATE);
    memset(&fu, 0, sizeof fu);
    if (flash_lock_state() != FLASH_LOCK_ON)
        return refuse(FWU_E_LOCK);
    for (int s = 0; s < FWU_SECTIONS; s++)
        if (!size[s] || size[s] > parts[s].limit - parts[s].base || (s == FWU_MCU && size[s] < FWU_SECTOR)) {
            fu.section = (uint8_t)s;
            return refuse(FWU_E_SIZE);
        }
    uint32_t need = 0;
    for (int s = 0; s < FWU_SECTIONS; s++) {
        fu.size[s] = size[s];
        fu.crc[s] = crc[s];
        if (flash_crc(s) == crc[s]) {
            fu.have |= (uint8_t)(1u << s);
            fu.got[s] = size[s];
        } else {
            need += (size[s] + 15u) & ~15u;
        }
    }
    if (need > room || (need && !ram)) {
        memset(&fu, 0, sizeof fu);
        return refuse(FWU_E_SIZE);
    }
    for (int s = 0; s < FWU_SECTIONS; s++)
        if (!has(s)) {
            fu.img[s] = ram;
            ram += (size[s] + 15u) & ~15u;
        }
    fu.state = FWU_RECEIVING;
    return 0;
}

int fwu_data(int s, uint32_t offset, const uint8_t *data, uint32_t n)
{
    if (fu.state != FWU_RECEIVING)
        return refuse(FWU_E_STATE);
    if (s < 0 || s >= FWU_SECTIONS || has(s) || offset != fu.got[s] || n > fu.size[s] - offset)
        return refuse(FWU_E_RANGE);
    memcpy(fu.img[s] + offset, data, n);
    fu.got[s] += n;
    return 0;
}

/* The application section's header as the bootloader's loader reads it (0x60002B2A): the two images inside the
   section, the first one loaded at 0 with a vector table the processor can start from. */
static int header_ok(const uint8_t *m, uint32_t size)
{
    if (size < HEADER + 8 || !blank(m, 8))
        return 0;
    uint32_t ia = rd32(m + 0x10), in = rd32(m + 0x14), il = rd32(m + 0x18);
    uint32_t sa = rd32(m + 0x1c), sn = rd32(m + 0x20), sl = rd32(m + 0x24);
    uint32_t start = FLASH_APP + HEADER, end = FLASH_APP + size;
    if (il != 0 || in < 8 || in > ITCM_MAX || ia < start || ia > end || in > end - ia)
        return 0;
    if (sl != SDRAM_BASE || sn > SDRAM_MAX || sa < start || sa > end || sn > end - sa)
        return 0;
    uint32_t sp = rd32(m + (ia - FLASH_APP)), reset = rd32(m + (ia - FLASH_APP) + 4);
    int ram = (sp > 0x20000000u && sp <= 0x20280000u) || (sp > SDRAM_BASE && sp <= SDRAM_BASE + SDRAM_MAX);
    return ram && !(sp & 3) && (reset & 1) && reset < in;
}

/* What differs from the flash, and how each sector gets there. */
static void plan(void)
{
    int was = marked();
    memset(fu.plan, 0, sizeof fu.plan);
    if (has(FWU_MCU)) {
        memcpy(fu.first, flash_ptr(FLASH_APP, FWU_SECTOR), FWU_SECTOR);
        memset(fu.first, 0xff, 8);
    } else {
        memcpy(fu.first, fu.img[FWU_MCU], FWU_SECTOR);
    }
    uint32_t g = 0;
    for (int s = 0; s < FWU_SECTIONS; g += part_sectors(s), s++) {
        if (has(s))
            continue;
        for (uint32_t i = 0; i < sectors_of(s); i++) {
            uint32_t n;
            const uint8_t *want = content(s, i, &n);
            const uint8_t *old = flash_ptr(parts[s].base + i * FWU_SECTOR, FWU_SECTOR);
            int skip = s == FWU_MCU && i == 0 && was ? 4 : 0;       /* the mark itself */
            if (memcmp(old + skip, want + skip, n - (uint32_t)skip) == 0)
                continue;
            fu.plan[g + i] = (uint8_t)(P_PROGRAM | (blank(old, FWU_SECTOR) ? 0 : P_ERASE));
            fu.sectors++;
        }
    }
    if (was && !fu.sectors) {               /* the flash holds all of it and would start it: nothing to do */
        fu.state = FWU_DONE;
        return;
    }
    if (was) {                              /* the mark goes first, so its sector is written again in any case */
        fu.unmark = 1;
        fu.plan[0] = P_PROGRAM | P_ERASE;
    }
    /* a block erase where it beats its sectors' (and writes back the ones that did not differ): only whole
       blocks of the section's own part, never where the flash's copy is all there is */
    g = 0;
    for (int s = 0; s < FWU_SECTIONS; g += part_sectors(s), s++) {
        if (has(s))
            continue;
        uint32_t count = sectors_of(s);
        for (uint32_t a = parts[s].base; a + FWU_BLOCK <= parts[s].limit; a += FWU_BLOCK) {
            uint32_t i0 = (a - parts[s].base) / FWU_SECTOR, erases = 0, programs = 0, inside = 0;
            for (uint32_t i = i0; i < i0 + FWU_BLOCK / FWU_SECTOR && i < count; i++) {
                inside++;
                erases += fu.plan[g + i] & P_ERASE ? 1 : 0;
                programs += fu.plan[g + i] & P_PROGRAM ? 1 : 0;
            }
            if (!erases || MS_BLOCK + MS_PROGRAM * inside >= MS_SECTOR * erases + MS_PROGRAM * programs)
                continue;
            for (uint32_t i = i0; i < i0 + inside; i++)
                fu.plan[g + i] = P_PROGRAM;
            fu.plan[g + i0] |= P_BLOCK;
        }
    }
    fu.total = (fu.unmark ? MS_MARK : 0) + MS_MARK;
    for (uint32_t i = 0; i < FWU_MAX_SECTORS; i++)
        fu.total += (fu.plan[i] & P_BLOCK ? MS_BLOCK : 0) + (fu.plan[i] & P_ERASE ? MS_SECTOR : 0) +
                    (fu.plan[i] & P_PROGRAM ? MS_PROGRAM : 0);
    for (int s = 0; s < FWU_SECTIONS; s++)
        fu.total += MS_CHECK(fu.size[s]);
    fu.phase = PH_UNMARK;
    fu.state = FWU_WRITING;
}

int fwu_commit(void)
{
    if (fu.state != FWU_RECEIVING)
        return refuse(FWU_E_STATE);
    for (int s = 0; s < FWU_SECTIONS; s++)
        if (fu.got[s] != fu.size[s]) {
            fu.section = (uint8_t)s;
            return refuse(FWU_E_INCOMPLETE);
        }
    for (int s = 0; s < FWU_SECTIONS; s++)
        if (!has(s) && crc32(0, fu.img[s], fu.size[s]) != fu.crc[s])
            return fail(FWU_E_CRC, s, parts[s].base);
    if (!has(FWU_MCU) && !header_ok(fu.img[FWU_MCU], fu.size[FWU_MCU]))
        return fail(FWU_E_HEADER, FWU_MCU, FLASH_APP);
    if (flash_lock_state() != FLASH_LOCK_ON)
        return fail(FWU_E_LOCK, 0, 0);
    plan();
    return 0;
}

/* the plan's sector `g`: its section and its number in it */
static int locate(uint32_t g, uint32_t *i)
{
    int s = 0;
    while (g >= part_sectors(s))
        g -= part_sectors(s++);
    *i = g;
    return s;
}

/* another try for a sector, if it has one left */
static int again(uint8_t *p)
{
    uint32_t tries = (*p & P_TRIES) >> 4;
    if (tries >= TRIES)
        return 0;
    *p = (uint8_t)((*p & ~P_TRIES) | (tries + 1) << 4);
    fu.retries++;
    return 1;
}

static void step_sector(void)
{
    while (fu.at < FWU_MAX_SECTORS && !(fu.plan[fu.at] & P_TODO))
        fu.at++;
    if (fu.at == FWU_MAX_SECTORS) {
        fu.phase = PH_CHECK;
        fu.at = 0;
        return;
    }
    uint32_t i;
    int s = locate(fu.at, &i);
    uint32_t addr = parts[s].base + i * FWU_SECTOR;
    uint8_t *p = &fu.plan[fu.at];
    if (*p & P_BLOCK) {
        *p &= (uint8_t)~P_BLOCK;
        if (flash_update_erase(addr, FWU_BLOCK) == 0) {
            fu.block_erases++;
            fu.done += MS_BLOCK;
            return;
        }
        /* its sectors one by one instead (all sixteen: the block is the part's, written or not) */
        for (uint32_t k = 0; k < FWU_BLOCK / FWU_SECTOR; k++)
            fu.plan[fu.at + k] |= P_ERASE;
        fu.total += MS_SECTOR * (FWU_BLOCK / FWU_SECTOR) - MS_BLOCK;
        fu.retries++;
        return;
    }
    if (*p & P_ERASE) {
        if (flash_update_erase(addr, FWU_SECTOR) == 0) {
            *p &= (uint8_t)~P_ERASE;
            fu.sector_erases++;
            fu.done += MS_SECTOR;
        } else if (!again(p)) {
            fail(FWU_E_ERASE, s, addr);
        }
        return;
    }
    uint32_t n;
    const uint8_t *src = content(s, i, &n);
    int err = 0;
    for (uint32_t off = 0; off < n && !err; off += FLASH_PAGE_SIZE) {
        uint32_t len = n - off < FLASH_PAGE_SIZE ? n - off : FLASH_PAGE_SIZE;
        if (!blank(src + off, len))
            err = flash_update_program(addr + off, src + off, len);
    }
    if (!err && memcmp(flash_ptr(addr, n), src, n) == 0) {
        *p = 0;
        fu.programs++;
        fu.done += MS_PROGRAM;
    } else if (again(p)) {
        *p |= P_ERASE | P_PROGRAM;
        fu.total += MS_SECTOR + MS_PROGRAM;
    } else {
        fail(FWU_E_PROGRAM, s, addr);
    }
}

int fwu_step(void)
{
    if (fu.state != FWU_WRITING)
        return fu.state;
    switch (fu.phase) {
    case PH_UNMARK:
        if (fu.unmark) {
            static const uint8_t zero[4];
            for (int k = 0; k < 3 && marked(); k++) {
                fu.retries += k ? 1 : 0;
                flash_update_program(FLASH_APP, zero, sizeof zero);
            }
            if (marked()) {                 /* nothing else was touched: the pedal still starts what it had */
                fail(FWU_E_UNMARK, FWU_MCU, FLASH_APP);
                break;
            }
            fu.done += MS_MARK;
        }
        fu.phase = PH_SECTORS;
        fu.at = 0;
        break;
    case PH_SECTORS:
        step_sector();
        break;
    case PH_CHECK: {
        int s = (int)fu.at;
        const uint8_t *p = flash_ptr(parts[s].base, fu.size[s]);
        if (!p || crc32(0, p, fu.size[s]) != fu.crc[s]) {
            fail(FWU_E_VERIFY, s, parts[s].base);
            break;
        }
        fu.done += MS_CHECK(fu.size[s]);
        if (++fu.at == FWU_SECTIONS)
            fu.phase = PH_MARK;
        break;
    }
    default: {
        static const uint8_t mark[4] = { 0x5a, 0x5a, 0x5a, 0x5a };
        for (int k = 0; k < 3 && !marked(); k++) {
            fu.retries += k ? 1 : 0;
            flash_update_program(FLASH_APP, mark, sizeof mark);
        }
        if (!marked()) {
            fail(FWU_E_MARK, FWU_MCU, FLASH_APP);
            break;
        }
        fu.done = fu.total;
        fu.state = FWU_DONE;
        break;
    }
    }
    return fu.state;
}

void fwu_status(struct fwu_status *out)
{
    memset(out, 0, sizeof *out);
    out->state = fu.state;
    out->error = fu.error;
    out->marked = (uint8_t)marked();
    out->have = fu.have;
    out->section = fu.section;
    out->offset = fu.offset;
    memcpy(out->got, fu.got, sizeof out->got);
    out->done = fu.done;
    out->total = fu.total;
    out->sectors = fu.sectors;
    out->block_erases = fu.block_erases;
    out->sector_erases = fu.sector_erases;
    out->programs = fu.programs;
    out->retries = fu.retries;
}
