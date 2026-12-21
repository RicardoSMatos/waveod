/*
 * The firmware update the application writes itself (fw/fw_update.c) on the PC's flash: what it refuses, what it
 * plans (nothing for the image the flash holds, sectors or blocks, no erase over blank flash), that the power
 * going in any of its operations never leaves an application the bootloader would start unless it is whole, that
 * a second try then finishes the job, that an operation failing once is tried again, and that not one byte outside
 * the four sections' parts changes (the bootloader, waveod's library and presets, the captures, the user IRs).
 */
#include "fw/bytes.h"
#include "fw/crc32.h"
#include "fw/flash_map.h"
#include "fw/fw_update.h"
#include "host/host.h"
#include "platform/flash.h"
#include "test.h"
#include <stdlib.h>
#include <string.h>

struct image {
    uint32_t size[FWU_SECTIONS], crc[FWU_SECTIONS];
    uint8_t *data[FWU_SECTIONS];
};

static uint8_t *flash, *ram;
#define ROOM 0x200000u

static const uint32_t base[FWU_SECTIONS] = { 0x20000u, 0x480000u, 0x700000u, 0x440000u };
static const uint32_t limit[FWU_SECTIONS] = { 0x2A0000u, 0x700000u, 0x73F000u, 0x480000u };

static void noise(uint8_t *p, uint32_t n, uint32_t seed)
{
    uint32_t x = seed * 2654435761u + 1;
    for (uint32_t i = 0; i < n; i++) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        p[i] = (uint8_t)(x >> 11);
    }
}

static void seal(struct image *im)
{
    for (int s = 0; s < FWU_SECTIONS; s++)
        im->crc[s] = crc32(0, im->data[s], im->size[s]);
}

/* an application section the bootloader's loader accepts: ITCM image of 0x800 bytes, the rest SDRAM */
static void header(uint8_t *m, uint32_t size)
{
    memset(m, 0xff, 8);
    memcpy(m + 8, "V122\0\0\0\0", 8);
    put32le(m + 0x10, FLASH_APP + 0x28);
    put32le(m + 0x14, 0x800);
    put32le(m + 0x18, 0);
    put32le(m + 0x1c, FLASH_APP + 0x28 + 0x800);
    put32le(m + 0x20, size - 0x28 - 0x800);
    put32le(m + 0x24, 0x80000000u);
    put32le(m + 0x28, 0x20008000u);
    put32le(m + 0x2c, 0x101);
}

static void make(struct image *im, const uint32_t size[FWU_SECTIONS], uint32_t seed)
{
    for (int s = 0; s < FWU_SECTIONS; s++) {
        im->size[s] = size[s];
        im->data[s] = malloc(size[s]);
        noise(im->data[s], size[s], seed * 4 + (uint32_t)s);
    }
    header(im->data[FWU_MCU], size[FWU_MCU]);
    seal(im);
}

static void copy(struct image *to, const struct image *from)
{
    for (int s = 0; s < FWU_SECTIONS; s++) {
        to->size[s] = from->size[s];
        to->data[s] = malloc(from->size[s]);
        memcpy(to->data[s], from->data[s], from->size[s]);
    }
    seal(to);
}

static void drop(struct image *im)
{
    for (int s = 0; s < FWU_SECTIONS; s++)
        free(im->data[s]);
}

/* as the bootloader's update leaves it: the sections and the mark */
static void install(const struct image *im)
{
    for (int s = 0; s < FWU_SECTIONS; s++)
        memcpy(flash + base[s], im->data[s], im->size[s]);
    put32le(flash + FLASH_APP, FWU_MARK);
}

static int marked(void)
{
    return rd32(flash + FLASH_APP) == FWU_MARK && rd32(flash + FLASH_APP + 4) == 0xffffffffu;
}

/* the flash holds the image (the mark's four bytes aside) */
static int holds(const struct image *im)
{
    for (int s = 0; s < FWU_SECTIONS; s++) {
        uint32_t skip = s == FWU_MCU ? 4 : 0;
        if (memcmp(flash + base[s] + skip, im->data[s] + skip, im->size[s] - skip) != 0)
            return 0;
    }
    return 1;
}

/* everything that is not a section's part is as in `snap` */
static int outside_kept(const uint8_t *snap)
{
    return memcmp(flash, snap, 0x20000u) == 0 && memcmp(flash + 0x2A0000u, snap + 0x2A0000u, 0x1A0000u) == 0 &&
           memcmp(flash + 0x740000u, snap + 0x740000u, FLASH_SIZE - 0x740000u) == 0;
}

static int send(const struct image *im)
{
    int err = fwu_begin(ram, ROOM, im->size, im->crc);
    if (err)
        return err;
    struct fwu_status st;
    fwu_status(&st);
    for (int s = 0; s < FWU_SECTIONS; s++)
        for (uint32_t at = st.got[s]; at < im->size[s];) {
            uint32_t n = im->size[s] - at < 5000 ? im->size[s] - at : 5000;
            if ((err = fwu_data(s, at, im->data[s] + at, n)) != 0)
                return err;
            at += n;
        }
    return 0;
}

/* the whole update; the state it ends in (or -error where it never started writing) */
static int run(const struct image *im, struct fwu_status *st)
{
    struct fwu_status own;
    int err = send(im);
    if (!err)
        err = fwu_commit();
    if (!err)
        for (int guard = 0; fwu_step() == FWU_WRITING && guard < 1000000; guard++)
            ;
    fwu_status(st ? st : &own);
    return err ? -err : (st ? st : &own)->state;
}

static void test_refusals(const struct image *old, const uint8_t *snap)
{
    static const uint8_t byte[2] = { 0, 0 };
    uint32_t b, l;
    for (int s = 0; s < FWU_SECTIONS; s++) {
        fwu_part(s, &b, &l);
        CHECK(b == base[s] && l == limit[s], "part %d is %#x-%#x", s, (unsigned)b, (unsigned)l);
    }
    /* the platform's own rules, whatever the engine asks */
    static const uint32_t never[] = { 0, 0x1000, 0x10000, 0x1f000, 0x2A0000, 0x3A3000, 0x40A000, 0x43f000, 0x740000,
                                      0x752000, 0x753000,
                                      0x780000, 0x7ff000 };
    for (unsigned i = 0; i < sizeof never / sizeof never[0]; i++)
        CHECK(flash_update_erase(never[i], FLASH_SECTOR_SIZE) == -1 && flash_update_program(never[i], byte, 1) == -1,
              "%#x is not the update's", (unsigned)never[i]);
    CHECK(flash_update_erase(0x10000, FLASH_BLOCK_SIZE) == -1 && flash_update_erase(0x290000 + 0x10000, 0x10000) == -1 &&
          flash_update_erase(0x750000, FLASH_BLOCK_SIZE) == -1 && flash_update_erase(0x430000, FLASH_BLOCK_SIZE) == -1 &&
          flash_update_erase(0x740000, FLASH_BLOCK_SIZE) == -1,
          "no block erase over the bootloader, the library, the user IRs or the captures (both areas)");
    CHECK(flash_update_program(0x1ffff, byte, 2) == -1 && flash_update_program(0x29ffff, byte, 2) == -1 &&
          flash_update_program(0x752fff, byte, 2) == -1 && flash_update_program(0x43ffff, byte, 2) == -1,
          "nothing across a part's border");
    CHECK(flash_update_erase(0x21000, 0x2000) == -1 && flash_update_erase(0x20800, FLASH_SECTOR_SIZE) == -1 &&
          flash_update_erase(0x21000, FLASH_BLOCK_SIZE) == -1, "erases are a sector or a block, aligned");
    host_flash_lock = FLASH_LOCK_NONE;
    CHECK(flash_update_erase(0x20000, FLASH_SECTOR_SIZE) == -1 && flash_update_program(0x20000, byte, 1) == -1,
          "nothing while the bootloader is not locked");
    CHECK(fwu_begin(ram, ROOM, old->size, old->crc) == FWU_E_LOCK, "no update without the lock");
    host_flash_lock = FLASH_LOCK_FAILED;
    CHECK(fwu_begin(ram, ROOM, old->size, old->crc) == FWU_E_LOCK, "nor with a lock that failed");
    host_flash_lock = FLASH_LOCK_ON;

    struct image im;
    copy(&im, old);
    im.data[FWU_DSP][100] ^= 1;
    seal(&im);
    uint32_t size[FWU_SECTIONS];
    for (int s = 0; s < FWU_SECTIONS; s++) {
        memcpy(size, im.size, sizeof size);
        size[s] = 0;
        CHECK(fwu_begin(ram, ROOM, size, im.crc) == FWU_E_SIZE, "section %d empty", s);
        size[s] = limit[s] - base[s] + 1;
        CHECK(fwu_begin(ram, ROOM, size, im.crc) == FWU_E_SIZE, "section %d past its part", s);
    }
    CHECK(fwu_begin(ram, im.size[FWU_DSP] - 1, im.size, im.crc) == FWU_E_SIZE, "no room in RAM");
    CHECK(fwu_data(FWU_DSP, 0, im.data[FWU_DSP], 16) == FWU_E_STATE && fwu_commit() == FWU_E_STATE &&
          fwu_step() == FWU_IDLE, "nothing before a begin");

    struct fwu_status st;
    CHECK(fwu_begin(ram, ROOM, im.size, im.crc) == 0, "begin");
    fwu_status(&st);
    CHECK(st.state == FWU_RECEIVING && st.have == 0x0d && st.marked == 1 && st.got[FWU_DSP] == 0 &&
          st.got[FWU_MCU] == im.size[FWU_MCU], "only the section that differs is wanted (have %#x)", st.have);
    CHECK(fwu_data(FWU_MCU, 0, im.data[FWU_MCU], 16) == FWU_E_RANGE, "no data for a section the flash holds");
    CHECK(fwu_data(FWU_DSP, 16, im.data[FWU_DSP], 16) == FWU_E_RANGE, "data out of order");
    CHECK(fwu_data(FWU_DSP, 0, im.data[FWU_DSP], im.size[FWU_DSP] + 1) == FWU_E_RANGE, "data past the section");
    CHECK(fwu_data(FWU_DSP, 0, im.data[FWU_DSP], 16) == 0 && fwu_commit() == FWU_E_INCOMPLETE,
          "commit before everything came");
    uint8_t wrong = (uint8_t)~im.data[FWU_DSP][im.size[FWU_DSP] - 1];
    CHECK(fwu_data(FWU_DSP, 16, im.data[FWU_DSP] + 16, im.size[FWU_DSP] - 17) == 0 &&
          fwu_data(FWU_DSP, im.size[FWU_DSP] - 1, &wrong, 1) == 0, "the rest, its last byte wrong");
    uint32_t ops = host_flash_update_ops;
    CHECK(fwu_commit() == FWU_E_CRC, "a section that is not the one announced");
    fwu_status(&st);
    CHECK(st.state == FWU_FAILED && st.error == FWU_E_CRC && st.section == FWU_DSP && st.marked == 1 &&
          host_flash_update_ops == ops && holds(old), "and nothing was written");

    /* application headers the bootloader could not start */
    static const struct {
        uint32_t at, value;
        const char *what;
    } bad[] = {
        { 0x00, 0x5a5a5a5au, "the mark in the file" },
        { 0x04, 0, "the mark's second word" },
        { 0x10, FLASH_APP + 0x20, "ITCM image inside the header" },
        { 0x14, 0x80001u, "ITCM image too large" },
        { 0x18, 0x1000, "ITCM image loaded elsewhere" },
        { 0x1c, 0x10000, "SDRAM image in the bootloader" },
        { 0x20, 0x400000, "SDRAM image past the section" },
        { 0x24, 0x60000000u, "SDRAM image loaded over the flash" },
        { 0x28, 0, "no stack" },
        { 0x28, 0x20008002u, "stack not aligned" },
        { 0x2c, 0x100, "reset vector not Thumb" },
        { 0x2c, 0x901, "reset vector outside the ITCM image" },
    };
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        memcpy(im.data[FWU_MCU], old->data[FWU_MCU], 0x40);
        put32le(im.data[FWU_MCU] + bad[i].at, bad[i].value);
        seal(&im);
        ops = host_flash_update_ops;
        int r = run(&im, &st);
        CHECK(r == -FWU_E_HEADER && st.state == FWU_FAILED && host_flash_update_ops == ops && marked() && holds(old),
              "%s: %d", bad[i].what, r);
    }
    CHECK(outside_kept(snap), "refusals wrote nothing");
    CHECK(fwu_reset() == 0, "reset");
    drop(&im);
}

static void test_plans(const struct image *old, const uint8_t *snap)
{
    struct fwu_status st;
    uint8_t *before = malloc(FLASH_SIZE);
    memcpy(before, flash, FLASH_SIZE);

    /* the same image: not one operation */
    uint32_t ops = host_flash_update_ops;
    CHECK(run(old, &st) == FWU_DONE && st.have == 0x0f && st.total == 0 && host_flash_update_ops == ops &&
          memcmp(flash, before, FLASH_SIZE) == 0, "the image the flash holds: nothing to do (%u ops)",
          (unsigned)(host_flash_update_ops - ops));

    /* one byte of the effect library: its sector, and the application's first (the mark) */
    struct image im;
    copy(&im, old);
    im.data[FWU_DSP][0x5123] ^= 0x10;
    seal(&im);
    CHECK(run(&im, &st) == FWU_DONE && st.have == 0x0d && st.sectors == 1 && st.block_erases == 0 &&
          st.sector_erases == 2 && st.programs == 2 && st.retries == 0, "one sector: %u erases, %u programs",
          (unsigned)st.sector_erases, (unsigned)st.programs);
    CHECK(marked() && holds(&im) && outside_kept(snap), "written, marked, nothing else touched");
    memcpy(before + FLASH_LIBRARY + 0x5000, flash + FLASH_LIBRARY + 0x5000, FWU_SECTOR);
    CHECK(memcmp(flash, before, FLASH_SIZE) == 0, "and no other sector of the flash");

    /* five sectors of a block: by sector; six: the whole block (270 + 16 x 7 ms against 6 x 69) */
    for (int k = 5; k <= 6; k++) {
        install(old);
        struct image b;
        copy(&b, old);
        for (int i = 0; i < k; i++)
            b.data[FWU_DSP][0x10000 + 0x2000 * i + 7] ^= 0x80;
        seal(&b);
        int r = run(&b, &st);
        CHECK(r == FWU_DONE && st.sectors == (uint32_t)k && st.block_erases == (k == 6 ? 1u : 0u) &&
              st.sector_erases == (k == 6 ? 1u : 6u) && st.programs == (k == 6 ? 17u : 6u) && holds(&b) && marked(),
              "%d sectors of a block: %u block + %u sector erases, %u programs", k, (unsigned)st.block_erases,
              (unsigned)st.sector_erases, (unsigned)st.programs);
        drop(&b);
    }

    /* over blank flash (a part that was never written, the erased end of a longer image): no erase */
    install(old);
    memset(flash + FLASH_FACTORY_BANK, 0xff, 0x40000);
    CHECK(run(old, &st) == FWU_DONE && st.have == 0x07 && st.sectors == old->size[FWU_BANK] / FWU_SECTOR &&
          st.block_erases == 0 && st.sector_erases == 1 && holds(old) && marked(),
          "blank flash is not erased: %u + %u erases", (unsigned)st.block_erases, (unsigned)st.sector_erases);

    /* a pedal without the mark (an update that stopped), holding the right image but for it: only the mark */
    install(old);
    memset(flash + FLASH_APP, 0xff, 4);
    ops = host_flash_update_ops;
    CHECK(run(old, &st) == FWU_DONE && st.have == 0x0f && marked() && holds(old) && host_flash_update_ops == ops + 1,
          "only the mark is missing: %u ops", (unsigned)(host_flash_update_ops - ops));
    put32le(flash + FLASH_APP, 0);
    CHECK(run(old, &st) == FWU_DONE && st.have == 0x0e && marked() && holds(old) && st.sector_erases == 1,
          "the mark taken away: the first sector again");

    /* a different image everywhere, shorter and longer sections */
    install(old);
    struct image new;
    uint32_t size[FWU_SECTIONS] = { 0x2b123, 0x2e800, 0x3f000, 0x3f001 };
    make(&new, size, 77);
    int r = run(&new, &st);
    CHECK(r == FWU_DONE && st.have == 0 && st.error == 0 && st.done == st.total && st.block_erases >= 12 &&
          st.retries == 0, "a new image: state %d, %u block + %u sector erases, %u programs", r,
          (unsigned)st.block_erases, (unsigned)st.sector_erases, (unsigned)st.programs);
    CHECK(marked() && holds(&new), "the new image is in the flash, marked");
    CHECK(outside_kept(snap), "bootloader, library, presets, captures, user IRs and records untouched");
    CHECK(host_flash_update_ops > 0 && fwu_begin(ram, ROOM, new.size, new.crc) == 0, "begin after a finished one");
    fwu_status(&st);
    CHECK(st.have == 0x0f, "which the flash now holds");

    /* the factory IRs' part ends in the middle of a block (0x73F000: then one sector, then Clone slots 25..33): sectors there, never a block */
    install(old);
    memcpy(flash + FLASH_IR_LIBRARY, new.data[FWU_IR], new.size[FWU_IR]);
    uint32_t blocks = host_flash_block_erases;
    r = run(old, &st);
    CHECK(r == FWU_DONE && st.have == 0x0b && host_flash_block_erases - blocks == 3 && st.sector_erases == 15 + 1 &&
          outside_kept(snap) && holds(old), "IRs up to 0x73F000: %u blocks, %u sectors",
          (unsigned)(host_flash_block_erases - blocks), (unsigned)st.sector_erases);

    drop(&new);
    drop(&im);
    free(before);
}

/* the start of each part (all the small images reach) as in `from` */
static void restore(const uint8_t *from)
{
    for (int s = 0; s < FWU_SECTIONS; s++)
        memcpy(flash + base[s], from + base[s], 0x20000);
}

/* The power goes in every operation of an update, one run each. */
static void test_power_cuts(const struct image *old, const struct image *new, const uint8_t *snap, const char *what)
{
    uint8_t *start = malloc(FLASH_SIZE);
    install(old);
    memcpy(start, flash, FLASH_SIZE);
    int cut = 1, bad_mark = 0, bad_state = 0, touched = 0, unrecovered = 0;
    for (;; cut++) {
        restore(start);
        host_flash_dead = 0;
        host_flash_cut = cut;
        struct fwu_status st;
        int r = run(new, &st);
        if (!host_flash_dead) {             /* it finished before the cut */
            CHECK(r == FWU_DONE && marked() && holds(new), "%s: the whole update", what);
            break;
        }
        bad_state += r != FWU_FAILED || st.marked;
        bad_mark += marked();               /* the bootloader would start something half written */
        touched += !outside_kept(snap);
        /* the application still runs (from RAM): the same update again, on the flash as the cut left it */
        host_flash_dead = 0;
        host_flash_cut = 0;
        r = run(new, &st);
        unrecovered += r != FWU_DONE || !marked() || !holds(new) || !outside_kept(snap);
    }
    host_flash_cut = 0;
    CHECK(cut > 30, "%s: %d operations", what, cut);
    CHECK(bad_mark == 0, "%s: %d cuts left a marked application", what, bad_mark);
    CHECK(bad_state == 0, "%s: %d cuts not reported as failed", what, bad_state);
    CHECK(touched == 0, "%s: %d cuts touched something else", what, touched);
    CHECK(unrecovered == 0, "%s: %d cuts a second update did not recover", what, unrecovered);

    /* each operation fails once: tried again, the update still ends well */
    int failed = 0, retried = 0, n = 1;
    for (;; n++) {
        restore(start);
        host_flash_fail = n;
        struct fwu_status st;
        int r = run(new, &st);
        if (host_flash_fail > 0)            /* past the last operation */
            break;
        failed += r != FWU_DONE || !marked() || !holds(new) || !outside_kept(snap);
        retried += st.retries > 0;
    }
    host_flash_fail = 0;
    CHECK(failed == 0, "%s: %d single failures of %d broke the update", what, failed, n - 1);
    CHECK(retried >= n - 3, "%s: %d of %d single failures retried", what, retried, n - 1);
    printf("firmware update, %s: the power cut in each of %d operations, each of them failing once\n", what, cut - 1);
    free(start);
}

void test_fw_update(void)
{
    flash = host_flash_image();
    uint8_t *saved = malloc(FLASH_SIZE), *snap = malloc(FLASH_SIZE);
    memcpy(saved, flash, FLASH_SIZE);
    int lock = host_flash_lock;
    host_flash_lock = FLASH_LOCK_ON;
    ram = malloc(ROOM);

    /* a flash full of other things: any write outside the sections' parts shows */
    noise(flash, FLASH_SIZE, 4242);
    for (int s = 0; s < FWU_SECTIONS; s++)
        memset(flash + base[s], 0xff, limit[s] - base[s]);
    struct image old;
    uint32_t size[FWU_SECTIONS] = { 0x23456, 0x31000, 0x3e800, 0x40000 };
    make(&old, size, 1);
    install(&old);
    memcpy(snap, flash, FLASH_SIZE);

    test_refusals(&old, snap);
    test_plans(&old, snap);

    /* small images for the power cuts (every operation is a run): a block and some sectors of the application */
    for (int s = 0; s < FWU_SECTIONS; s++)
        memset(flash + base[s], 0xff, limit[s] - base[s]);
    struct image a, b, c;
    uint32_t small[FWU_SECTIONS] = { 0x11800, 0x2c00, 0x2000, 0x1800 };
    make(&a, small, 5);
    make(&b, small, 6);
    test_power_cuts(&a, &b, snap, "all sections");
    copy(&c, &a);
    noise(c.data[FWU_DSP] + 0x1000, 0x1000, 9);
    seal(&c);
    test_power_cuts(&a, &c, snap, "the effect library alone");

    struct fwu_status st;
    install(&a);
    CHECK(send(&b) == 0 && fwu_commit() == 0 && fwu_step() == FWU_WRITING, "writing");
    CHECK(fwu_begin(ram, ROOM, a.size, a.crc) == FWU_E_STATE && fwu_reset() == -1 &&
          fwu_data(FWU_DSP, 0, a.data[FWU_DSP], 1) == FWU_E_STATE && fwu_commit() == FWU_E_STATE,
          "nothing interrupts the writing");
    fwu_status(&st);
    CHECK(st.state == FWU_WRITING && st.marked == 0 && st.done > 0 && st.done < st.total, "progress %u of %u",
          (unsigned)st.done, (unsigned)st.total);
    while (fwu_step() == FWU_WRITING)
        ;
    CHECK(marked() && holds(&b) && fwu_reset() == 0, "and it ends");

    /* a section the flash held when the update began and does not hold when it ends: the last check, read from
       the flash, finds it and there is no mark; the next update sends that section too */
    install(&a);
    struct image d;
    copy(&d, &a);
    noise(d.data[FWU_MCU] + 0x3000, 0x800, 21);
    seal(&d);
    CHECK(send(&d) == 0, "sent");
    fwu_status(&st);
    flash[FLASH_LIBRARY + 0x1234] ^= 0x04;
    CHECK(st.have == 0x0e && fwu_commit() == 0, "committed (have %#x)", st.have);
    while (fwu_step() == FWU_WRITING)
        ;
    fwu_status(&st);
    CHECK(st.state == FWU_FAILED && st.error == FWU_E_VERIFY && st.section == FWU_DSP && !st.marked && !marked(),
          "a section that changed under the update: state %d error %d section %d", st.state, st.error, st.section);
    CHECK(run(&d, &st) == FWU_DONE && st.have == 0x0d && marked() && holds(&d) && outside_kept(snap),
          "the next one repairs it (have %#x)", st.have);

    drop(&a);
    drop(&b);
    drop(&c);
    drop(&d);
    drop(&old);
    free(ram);
    host_flash_lock = lock;
    host_flash_dead = host_flash_cut = host_flash_fail = 0;
    memcpy(flash, saved, FLASH_SIZE);
    free(saved);
    free(snap);
}
