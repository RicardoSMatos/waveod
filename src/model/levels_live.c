#include "model/levels_live.h"
#include "engine/level_taps.h"
#include "platform/sdram.h"
#include <string.h>
#include "platform/sdram_code.h"           /* main-loop code: SDRAM, not ITCM */

static struct {
    struct levels lv;
    uint32_t rev;
    uint32_t loads, shape, settings;        /* the preset as last looked at */
    uint32_t switches;                      /* ... and as the readings were taken: all but the knobs, */
    float knobs[PRESET_SLOTS][PRESET_KNOBS];        /* and the knobs */
    uint32_t lease_ms;
    uint8_t held, leased, on, state;
} s SDRAM_BSS;

/* a knob is not where it was when the reading started, by more than a pedal at rest moves it (levels_knob_moved) */
static int knobs_moved(const struct rig *r)
{
    const struct preset *p = &r->preset;
    for (int i = 0; i < PRESET_SLOTS; i++)
        for (int k = 0; k < PRESET_KNOBS; k++) {
            float was = s.knobs[i][k], now = p->slot[i].knobs[k];
            if (was == now)
                continue;
            struct rig_param rp;
            int n = rig_param_count(r, i), found = 0;
            for (int j = 0; j < n && !found; j++)
                found = rig_param(r, i, j, &rp) == 0 && rp.def.idx == k;
            if (!found || levels_knob_moved(was, now, rp.def.min, rp.def.max))
                return 1;
        }
    return 0;
}

/* The columns as the preset is now; what was measured for another preset, chain or setting dropped. The preset
   itself is compared, not the rig's change count: not every change that sets a level moves that (a merge's mix on
   a preset already edited). */
static void follow(const struct rig *r)
{
    const struct preset *p = &r->preset;
    uint32_t shape = levels_shape(p), settings = levels_settings(p);
    if (r->loads == s.loads && shape == s.shape && settings == s.settings)
        return;
    int other = r->loads != s.loads || shape != s.shape;
    uint32_t switches = levels_switches(p);
    s.settings = settings;
    if (!other && switches == s.switches && !knobs_moved(r))
        return;                             /* a knob a step from where it was: the same setting */
    if (other)
        levels_clear(&s.lv);
    else
        levels_restart(&s.lv);
    if (s.on)
        level_taps_restart();               /* the frame being summed holds the sound of before */
    s.loads = r->loads;
    s.shape = shape;
    s.switches = switches;
    for (int i = 0; i < PRESET_SLOTS; i++)
        memcpy(s.knobs[i], p->slot[i].knobs, sizeof s.knobs[i]);
    levels_layout(&s.lv, p);
    s.rev++;
}

static void start(const struct rig *r)
{
    if (s.on)
        return;
    levels_clear(&s.lv);                    /* what an earlier look left is old */
    s.loads = r->loads - 1;                 /* follow() takes the preset as new */
    follow(r);
    s.state = LEVELS_NONE;
    s.on = 1;
    level_taps_watch(&r->chain);
}

void levels_live_hold(const struct rig *r, uint32_t now_ms)
{
    (void)now_ms;
    s.held = 1;
    start(r);
}

void levels_live_release(void)
{
    s.held = 0;                             /* the next poll stops the engine, unless the editor looks */
}

void levels_live_lease(const struct rig *r, uint32_t now_ms)
{
    s.leased = 1;
    s.lease_ms = now_ms;
    start(r);
    follow(r);                              /* the answer is the preset's as it is now */
}

void levels_live_poll(const struct rig *r, uint32_t now_ms)
{
    if (s.leased && now_ms - s.lease_ms >= LEVELS_LEASE_MS)
        s.leased = 0;
    if (!s.held && !s.leased) {
        if (s.on) {
            s.on = 0;
            level_taps_watch(0);            /* no cost in the audio while no one looks */
            s.rev++;
        }
        return;
    }
    start(r);
    follow(r);
    struct level_frame f;
    int changed = 0;
    while (level_taps_read(&f))
        changed |= levels_feed(&s.lv, &f, now_ms);
    int state = levels_state(&s.lv, now_ms);
    if (changed || state != s.state) {
        s.state = (uint8_t)state;
        s.rev++;
    }
}

const struct levels *levels_live(void)
{
    return &s.lv;
}

int levels_live_on(void)
{
    return s.on;
}

uint32_t levels_live_rev(void)
{
    return s.rev;
}
