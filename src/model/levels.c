#include "model/levels.h"
#include "fw/library.h"
#include "model/route.h"
#include "dsp/fmath.h"
#include <string.h>
#include "ui/sdram_code.h"           /* last: the main loop's, runs from SDRAM */

#define DB_PER_LN 4.3429448f            /* 10 / ln 10 */

/* 10 log10 of a ratio of energies */
static float db_of(float num, float den)
{
    if (num <= 0.0f || den <= 0.0f)
        return -99.0f;
    float d = logf(num / den) * DB_PER_LN;
    return d < -99.0f ? -99.0f : d > 99.0f ? 99.0f : d;
}

/* an energy over `samples` frames as an RMS in dB on the PRESET meter's scale */
static float rms_db(float energy, float samples)
{
    return db_of(energy * (LEVEL_SCALE * LEVEL_SCALE), 2.0f * samples);
}

static int group_of(const struct preset_route *r, int cell, int plain)
{
    if (!plain)
        return LGRP_ROW1 + cell / ROUTE_COLS;
    if (r->mode == ROUTE_SERIAL)
        return LGRP_NONE;
    int lane = route_lane(r, cell), dual = r->mode == ROUTE_DUAL;
    return lane == ROUTE_A ? (dual ? LGRP_L : LGRP_A) : lane == ROUTE_B ? (dual ? LGRP_R : LGRP_B) : LGRP_NONE;
}

static struct levels_col *add(struct levels_col *out, int *n, int kind)
{
    if (*n >= LEVELS_COLS)
        return 0;
    struct levels_col *c = &out[(*n)++];
    memset(c, 0, sizeof *c);
    c->kind = (uint8_t)kind;
    c->slot = -1;
    c->on = 1;
    return c;
}

static void add_block(struct levels_col *out, int *n, const struct preset *p, int slot, int plain)
{
    if (slot < 0 || slot >= PRESET_SLOTS)
        return;
    struct levels_col *c = add(out, n, LCOL_BLOCK);
    if (!c)
        return;
    int cell = p->route.cell[slot];
    c->slot = (int8_t)slot;
    c->on = p->slot[slot].on != 0;
    c->lane = (int8_t)route_lane(&p->route, cell);
    c->group = (uint8_t)group_of(&p->route, cell, plain);
}

void levels_layout(struct levels *l, const struct preset *p)
{
    struct levels_col col[LEVELS_COLS];
    struct route_plan pl;
    int n = 0, mixes = 0, plain = route_plain(&p->route);
    if (!route_plan(&p->route, &pl) || pl.series) {
        for (int pos = 0; pos < p->count && pos < PRESET_SLOTS; pos++)
            add_block(col, &n, p, p->order[pos], plain);
    } else {
        for (int i = 0; i < pl.nop; i++) {
            const struct route_op *op = &pl.op[i];
            if (op->kind == ROP_RUN && op->b < pl.nseg) {
                for (int cell = pl.seg[op->b].first; cell < pl.seg[op->b].end; cell++)
                    add_block(col, &n, p, route_slot_at(p, cell), plain);
            } else if (op->kind == ROP_MIX) {
                struct levels_col *c = mixes < LEVEL_MIXES ? add(col, &n, LCOL_MIX) : 0;
                if (c) {
                    c->mix = (uint8_t)mixes;
                    c->joint3 = op->row == 2;
                }
                mixes++;
            }
        }
    }
    if (n >= LEVELS_COLS)                       /* the outputs always have their column */
        n = LEVELS_COLS - 1;
    add(col, &n, LCOL_OUT);
    for (int i = 0; i < n; i++) {               /* a column that is what it was keeps its reading */
        const struct levels_col *old = &l->col[i];
        if (i < l->cols && old->kind == col[i].kind && old->slot == col[i].slot && old->mix == col[i].mix) {
            col[i].known = old->known;
            col[i].db = old->db;
            col[i].in_db = old->in_db;
        }
    }
    memcpy(l->col, col, sizeof(struct levels_col) * (unsigned)n);
    l->cols = (uint8_t)n;
    l->plain = (uint8_t)plain;
    if (!l->full)
        l->full = 12;
}

void levels_clear(struct levels *l)
{
    l->n = l->head = 0;
    l->any = 0;
    l->full = 12;
    for (int i = 0; i < LEVELS_COLS; i++)
        l->col[i].known = 0;
}

void levels_restart(struct levels *l)
{
    l->n = l->head = 0;
}

/* the scale: up at once, down only when the largest change is well inside the smaller one (a reading that moves
   about a limit does not flip it) */
static void rescale(struct levels *l)
{
    float peak = 0.0f;
    for (int i = 0; i < l->cols; i++) {
        const struct levels_col *c = &l->col[i];
        float a = c->db < 0 ? -c->db : c->db;
        if (c->known && c->on && a > peak)
            peak = a;
    }
    int full = l->full ? l->full : 12;
    while (full < LEVELS_MAX_DB && peak > (float)full)
        full += 6;
    while (full > 12 && peak < (float)(full - 6) * 0.85f)
        full -= 6;
    l->full = (uint8_t)full;
}

static void work_out(struct levels *l)
{
    struct level_frame s;
    memset(&s, 0, sizeof s);
    for (int k = 0; k < l->n; k++) {
        const struct level_frame *f = &l->ring[k];
        s.samples += f->samples;
        s.in += f->in;
        s.outs += f->outs;
        s.preset += f->preset;
        for (int i = 0; i < PRESET_SLOTS; i++) {
            s.slot_in[i] += f->slot_in[i];
            s.slot_out[i] += f->slot_out[i];
        }
        for (int i = 0; i < LEVEL_MIXES; i++) {
            s.mix_in[i] += f->mix_in[i];
            s.mix_out[i] += f->mix_out[i];
        }
    }
    if (!s.samples)
        return;
    float samples = (float)s.samples;
    for (int i = 0; i < l->cols; i++) {
        struct levels_col *c = &l->col[i];
        float in, out;
        if (c->kind == LCOL_BLOCK) {
            in = s.slot_in[c->slot];
            out = s.slot_out[c->slot];
        } else if (c->kind == LCOL_MIX) {
            in = s.mix_in[c->mix];
            out = s.mix_out[c->mix];
        } else {
            in = s.outs;
            out = s.preset;
        }
        c->in_db = rms_db(in, samples);
        c->known = c->in_db > LEVELS_FLOOR_DB;
        c->db = c->known ? db_of(out, in) : 0.0f;
    }
    l->in_db = rms_db(s.in, samples);
    l->preset_db = rms_db(s.preset, samples);
    l->any = 1;
    rescale(l);
}

int levels_feed(struct levels *l, const struct level_frame *f, uint32_t now_ms)
{
    if (!f->samples || rms_db(f->in, (float)f->samples) < LEVELS_GATE_DB)
        return 0;
    l->ring[l->head] = *f;
    l->head = (uint8_t)((l->head + 1) % LEVELS_WINDOW);
    if (l->n < LEVELS_WINDOW)
        l->n++;
    l->played_ms = now_ms;
    work_out(l);
    return 1;
}

int levels_state(const struct levels *l, uint32_t now_ms)
{
    if (!l->any)
        return LEVELS_NONE;
    return l->n && now_ms - l->played_ms < LEVELS_LIVE_MS ? LEVELS_LIVE : LEVELS_HELD;
}

int levels_drive_after(const struct levels *l, const struct preset *p, int col)
{
    if (col < 0 || col >= l->cols || l->col[col].kind != LCOL_BLOCK)
        return -1;
    const struct levels_col *c = &l->col[col];
    int found = -1;
    for (int j = col + 1; j < l->cols; j++) {
        const struct levels_col *d = &l->col[j];
        if (d->kind != LCOL_BLOCK || !d->on)
            continue;
        int menu = p->slot[d->slot].menu;
        if (menu != MENU_DRV && menu != MENU_AMP && menu != MENU_CLONE)
            continue;
        /* on its path: the same lane, or in the plain modes what all lanes come from / go into */
        if (d->lane == c->lane || (l->plain && (c->lane == ROUTE_PRE || d->lane == ROUTE_POST)))
            found = d->slot;
    }
    return found;
}

/* (kept out of line and small: unrolled into its callers at -O3, this was 6 KB of the SDRAM's code) */
__attribute__((noinline, minsize)) static uint32_t fnv(uint32_t h, const void *data, unsigned n)
{
    const uint8_t *b = data;
    while (n--)
        h = (h ^ *b++) * 16777619u;
    return h;
}

__attribute__((noinline, minsize)) uint32_t levels_shape(const struct preset *p)
{
    uint32_t h = 2166136261u;
    h = fnv(h, &p->count, sizeof p->count);
    h = fnv(h, &p->route.mode, sizeof p->route.mode);
    h = fnv(h, &p->route.split, sizeof p->route.split);
    h = fnv(h, &p->route.merge, sizeof p->route.merge);
    h = fnv(h, p->order, sizeof p->order);
    h = fnv(h, p->route.cell, sizeof p->route.cell);
    for (int i = 0; i < PRESET_SLOTS; i++)
        h = fnv(h, &p->slot[i].id, sizeof p->slot[i].id);
    return h;
}

__attribute__((noinline, minsize)) uint32_t levels_switches(const struct preset *p)
{
    uint32_t h = 2166136261u;
    h = fnv(h, &p->volume, sizeof p->volume);
    h = fnv(h, &p->pan, sizeof p->pan);
    for (int i = 0; i < PRESET_SLOTS; i++)          /* field by field: the struct's padding is not the preset's */
        h = fnv(h, &p->slot[i].on, sizeof p->slot[i].on);
    return fnv(h, &p->route, sizeof p->route);
}

__attribute__((noinline, minsize)) uint32_t levels_settings(const struct preset *p)
{
    uint32_t h = levels_switches(p);
    for (int i = 0; i < PRESET_SLOTS; i++)
        h = fnv(h, p->slot[i].knobs, sizeof p->slot[i].knobs);
    return h;
}

int levels_knob_moved(float was, float now, float min, float max)
{
    float d = now < was ? was - now : now - was, range = max - min;
    return range <= 0.0f || d > range * LEVELS_KNOB_REST;
}
