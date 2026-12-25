/*
 * Poly Synth's models as its editor shows them (poly_synth_editor.c): what each model makes of each of the block's
 * knobs. The block has one list of knobs for nine models, and a model reads a knob its own way: over its own range
 * (Brass: Detune 24 is 15 cents), as another thing (Bell: Cutoff is the FM amount) or not at all.
 *
 *   ps_voice()  the knobs -> the model's values, as the block's own reading of them (docs/poly_synth.md, "Models")
 *   ps_read()   a knob -> its name and its value in the model, for a card of the dock
 *
 * This is the block's reading written a second time, for the screen: ps_voice() is the one place that has to follow
 * the block when a model changes. A filter's frequency is the one at C4: the models' filters follow the note.
 *
 * No statics that change, no texts of its own outside the named constants; needs expf (dsp/fmath.h). The firmware
 * includes it after ui/sdram_code.h: its code and its words are the screen's, and go where the screen's go.
 */
#pragma once

#include "dsp/fmath.h"
#include <stdint.h>

/* the block's parameters, in its descriptor's order */
enum {
    PS_DRY, PS_WAVE, PS_SUB, PS_DETUNE, PS_CUTOFF, PS_RESO, PS_ENV, PS_DECAY, PS_ATTACK, PS_RELEASE, PS_SUSTAIN,
    PS_GATE, PS_LEVEL, PS_MODEL, PS_MOTION, PS_KNOBS
};
enum { PS_CLASSIC, PS_LEAD, PS_PAD, PS_STRINGS, PS_BRASS, PS_BELL, PS_ORGAN, PS_BASS, PS_SUPER, PS_MODELS };
enum { PS_OSC_VA, PS_OSC_FM, PS_OSC_ORGAN, PS_OSC_SUPER };
enum {
    PS_F_LADDER,                                /* four poles, each voice's */
    PS_F_SVF,                                   /* two poles, each voice's */
    PS_F_SUM,                                   /* no filter of the voice's: a low-pass on the voices' sum */
    PS_F_FM,                                    /* none: the FM amount is the brightness */
};

#define PS_BARS    6                            /* the organ's drawbars: 16', 8', 5 1/3', 4', 2 2/3', 2' */
#define PS_CUT_LO  60.0f                        /* Hz: a voice's filter at 0 octaves */
#define PS_WAVES   4
#define PS_GATE_END 14                          /* dB under the Gate where every note ends */

struct ps_voice {
    int model, wave, osc, filt;
    float sub;                                  /* the square an octave below, 0..1 */
    float det;                                  /* cents between the two oscillators (the supersaw: its spread) */
    float bmix, bratio, pw;                     /* the second oscillator: its level (0: none), its ratio; the pulse's
                                                   width */
    float cut, env_oct, fsus, res;              /* a voice's filter: octaves over PS_CUT_LO, the pick's octaves, the
                                                   share of them a held note keeps, the feedback (ladder: to 4) or
                                                   what is taken off the damping (2 poles: to 1) */
    float lpf;                                  /* PS_F_SUM: Hz */
    float dec_ms, att_ms, rel_ms;               /* the filter's fall, the voice's swell and fall */
    float adec_ms;                              /* a struck sound's own decay (0: none) */
    float ratio, index, ienv;                   /* FM: the modulator's ratio, the index in radians, the strike's share */
    float bar[PS_BARS], perc;                   /* the organ */
    float rotary;                               /* its speaker, Hz (0: stopped) */
};

/* the larger ones, once each and not in every place that calls them */
#define PS_FN static __attribute__((noinline, unused))

static inline float ps_clamp(float v, float lo, float hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static inline float ps_exp2(float x)
{
    return expf(x * 0.69314718f);
}

/* the Model knob's model: a whole number of 1..8, anything else is Classic (as the block) */
static inline int ps_model(float k)
{
    return k > 0.5f && k < (float)PS_MODELS - 0.5f ? (int)(k + 0.5f) : PS_CLASSIC;
}

PS_FN void ps_voice(struct ps_voice *v, const float *k)
{
    static const float bars[PS_WAVES][PS_BARS] = { { 0.4f, 1.0f, 0.8f, 0.6f, 0.3f, 0.4f }, { 0.0f, 1.0f, 0.0f, 0.0f, 0.7f, 0.0f },
                                                   { 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.5f, 0.0f, 0.0f } };
    const int model = ps_model(k[PS_MODEL]), wave = (int)ps_clamp(k[PS_WAVE] + 0.5f, 0.0f, 3.0f);
    const float cut = ps_clamp(k[PS_CUTOFF], 0.0f, 100.0f), res = ps_clamp(k[PS_RESO], 0.0f, 100.0f);
    const float env = ps_clamp(k[PS_ENV], 0.0f, 100.0f), dec = ps_clamp(k[PS_DECAY], 10.0f, 2000.0f);
    const float att = ps_clamp(k[PS_ATTACK], 0.0f, 500.0f), rel = ps_clamp(k[PS_RELEASE], 10.0f, 2000.0f);
    const float det = ps_clamp(k[PS_DETUNE], 0.0f, 50.0f), sub = ps_clamp(k[PS_SUB] * 0.01f, 0.0f, 1.0f);
    const float mot = ps_clamp(k[PS_MOTION] * 0.01f, 0.0f, 1.0f);
    *v = (struct ps_voice){ .model = model, .wave = wave, .osc = PS_OSC_VA, .filt = PS_F_LADDER, .sub = sub, .det = det,
                            .bmix = det > 0.0f ? 1.0f : 0.0f, .bratio = 1.0f, .pw = wave == 2 ? 0.25f : 0.5f,
                            .cut = cut * 0.075f, .env_oct = env * 0.06f, .res = res * 0.039f,
                            .dec_ms = dec, .att_ms = att, .rel_ms = rel };
    switch (model) {
    case PS_CLASSIC:                            /* two oscillators and a sub, a ladder struck by the pick */
        break;
    case PS_LEAD:                               /* two oscillators, a ladder that follows the keys, a late vibrato */
        if (wave == 3) {                        /* Soft: a triangle and its octave */
            v->bratio = 2.0f;
            v->bmix = 0.4f;
        }
        if (wave == 2)
            v->pw = 0.3f;
        v->cut = 2.0f + cut * 0.055f;
        v->env_oct = env * 0.03f;
        v->res = res * 0.032f;
        v->fsus = 0.3f;
        v->att_ms = att > 2.0f ? att : 2.0f;
        break;
    case PS_PAD:                                /* a saw over a moving pulse, a soft ladder, slow, a chorus */
        if (wave == 3 && sub < 0.3f)
            v->sub = 0.3f;
        v->bmix = det > 0.0f ? 0.8f : 0.0f;
        v->cut = 3.0f + cut * 0.045f;
        v->env_oct = env * 0.02f;
        v->fsus = 0.6f;
        v->dec_ms = dec * 3.0f;
        v->res = res * 0.02f;
        v->att_ms = 60.0f + att * 2.0f;
        v->rel_ms = rel * 3.0f;
        break;
    case PS_STRINGS:                            /* a string machine: saws in octaves, an ensemble */
        v->filt = PS_F_SUM;
        v->bratio = wave == 3 ? 0.5f : 2.0f;
        v->bmix = wave == 3 ? 0.8f : 0.6f;
        if (wave == 2)
            v->pw = 0.2f;
        v->lpf = 1750.0f * ps_exp2(cut * 0.04f) * (wave == 3 ? 0.6f : 1.0f);
        v->att_ms = 50.0f + att * 2.0f;
        v->rel_ms = rel * 2.5f;
        break;
    case PS_BRASS:                              /* two saws, a 2-pole filter that swells open, a late vibrato */
        v->filt = PS_F_SVF;
        v->bmix = 1.0f;
        v->det = 3.0f + det * 0.5f;
        if (wave == 2)
            v->pw = 0.35f;
        v->cut = 1.5f + cut * 0.05f;
        v->env_oct = env * 0.05f;
        v->fsus = 0.55f;
        v->dec_ms = dec * 2.0f;
        v->res = res * 0.0085f;
        v->att_ms = att > 8.0f ? att : 8.0f;
        break;
    case PS_BELL:                               /* two sines, one bending the other, struck by the pick */
        v->osc = PS_OSC_FM;
        v->filt = PS_F_FM;
        v->sub = 0.0f;
        v->bmix = 0.0f;
        v->ratio = wave == 0 ? 3.5f : wave == 1 ? 1.4142f : wave == 2 ? 1.0f : 2.0f;
        v->index = (0.5f + cut * 0.04f) * (wave == 3 ? 0.5f : 1.0f);
        v->ienv = env * 0.01f;
        v->dec_ms = dec * 2.0f;
        v->adec_ms = 400.0f + rel * 4.0f;
        v->att_ms = att < 20.0f ? att : 20.0f;
        break;
    case PS_ORGAN:                              /* drawbars, a percussion, a rotary speaker */
        v->osc = PS_OSC_ORGAN;
        v->filt = PS_F_SUM;
        for (int i = 0; i < PS_BARS; i++)
            v->bar[i] = bars[wave][i];
        v->bar[0] += sub;
        v->sub = 0.0f;
        v->bmix = 0.0f;
        v->perc = env * 0.01f;
        v->lpf = 1000.0f * ps_exp2(cut * (1.0f / 18.0f));
        v->att_ms = (att < 5.0f ? att : 5.0f) + 1.0f;
        v->rel_ms = rel * 0.3f;
        v->rotary = mot < 0.05f ? 0.0f : mot < 0.5f ? 0.8f : 6.7f;
        break;
    case PS_BASS:                               /* an octave under the notes, a driven ladder, a short envelope */
        v->bmix = mot < 0.25f ? mot * 3.2f : 0.8f;
        v->det = mot * 12.0f;
        v->cut = 1.0f + cut * 0.05f;
        v->env_oct = env * 0.05f;
        v->fsus = 0.15f;
        v->dec_ms = dec * 0.8f;
        v->att_ms = att > 1.0f ? att : 1.0f;
        break;
    default:                                    /* PS_SUPER: seven saws for each note, a ladder, a chorus */
        v->osc = PS_OSC_SUPER;
        v->bmix = 0.0f;
        v->det = 6.0f + det * 0.9f;
        v->cut = 3.0f + cut * 0.05f;
        v->env_oct = env * 0.04f;
        v->fsus = 0.5f;
        v->res = res * 0.02f;
        v->att_ms = att > 5.0f ? att : 5.0f;
        v->rel_ms = rel * 2.0f;
        break;
    }
    if (v->lpf > 16000.0f)
        v->lpf = 16000.0f;
}

/* a voice's filter where a held note leaves it (pick 0) or where the pick throws it (1), Hz, at C4 */
static inline float ps_cut_hz(const struct ps_voice *v, int pick)
{
    const float hz = PS_CUT_LO * ps_exp2(v->cut + v->env_oct * (pick ? 1.0f : v->fsus));
    return hz > 20000.0f ? 20000.0f : hz;
}

/* ---------------------------------------------------------------- the words */

static const char PSW_CUTOFF[] = "Cutoff";
static const char PSW_TONE[] = "Tone";
static const char PSW_FM[] = "FM amount";
static const char PSW_STRIKE[] = "Strike";
static const char PSW_STRIKE_DEC[] = "Strike decay";
static const char PSW_RING[] = "Ring";
static const char PSW_PERC[] = "Percussion";
static const char PSW_PERC_DEC[] = "Perc decay";
static const char PSW_BAR16[] = "16' bar";
static const char PSW_SPREAD[] = "Spread";
static const char PSW_SECOND[] = "Second saw";
static const char PSW_RATIO[] = "Ratio";
static const char PSW_DRAWBARS[] = "Drawbars";
static const char PSW_VIBRATO[] = "Vibrato";
static const char PSW_CHORUS[] = "Chorus";
static const char PSW_ENSEMBLE[] = "Ensemble";
static const char PSW_ROTARY[] = "Rotary";
static const char PSW_GRIT[] = "Grit";
static const char PSW_STOPPED[] = "Stopped";
static const char PSW_SLOW[] = "Slow";
static const char PSW_FAST[] = "Fast";
static const char PSW_PAD0[] = "Saw + pulse";
static const char PSW_PAD3[] = "Soft + sub";
static const char PSW_STR0[] = "Octave up";
static const char PSW_STR3[] = "Octave down";
static const char PSW_BELL0[] = "Bell 3.5";
static const char PSW_BELL1[] = "Gong 1.41";
static const char PSW_BELL2[] = "E-piano 1";
static const char PSW_BELL3[] = "Soft 2";
static const char PSW_ORG0[] = "Full";
static const char PSW_ORG1[] = "8' + 2 2/3'";
static const char PSW_ORG2[] = "Low three";
static const char PSW_ORG3[] = "8' + 4'";
static const char PSW_MIN1[] = "min 1 ms";
static const char PSW_MIN2[] = "min 2 ms";
static const char PSW_MIN5[] = "min 5 ms";
static const char PSW_MIN8[] = "min 8 ms";
static const char PSW_MAX6[] = "max 6 ms";
static const char PSW_MAX20[] = "max 20 ms";
static const char PSW_MIN30[] = "min 30%";
static const char PSU_HZ[] = " Hz";
static const char PSU_KHZ[] = " kHz";
static const char PSU_MS[] = " ms";
static const char PSU_S[] = " s";
static const char PSU_CT[] = " ct";
static const char PSU_OCT[] = " oct";
static const char PSU_PCT[] = "%";

/* v to the nearest whole, or tenth (tenths: 1 = always, 2 = when it is not whole), then the unit */
PS_FN void ps_num(char *out, float v, int tenths, const char *unit)
{
    char digits[12], *o = out;
    const int neg = v < 0.0f;
    unsigned n = (unsigned)((neg ? -v : v) * 10.0f + 0.5f), whole, d = 0;
    if (tenths == 2 && n % 10u == 0)
        tenths = 0;
    if (!tenths)
        n = (unsigned)((neg ? -v : v) + 0.5f) * 10u;
    whole = n / 10u;
    if (neg && n)
        *o++ = '-';
    do {
        digits[d++] = (char)('0' + whole % 10u);
        whole /= 10u;
    } while (whole && d < sizeof digits);
    while (d)
        *o++ = digits[--d];
    if (tenths) {
        *o++ = '.';
        *o++ = (char)('0' + n % 10u);
    }
    while (*unit)
        *o++ = *unit++;
    *o = 0;
}

PS_FN void ps_hz(char *out, float hz)
{
    if (hz >= 999.5f)
        ps_num(out, hz * 0.001f, 1, PSU_KHZ);
    else
        ps_num(out, hz, 0, PSU_HZ);
}

PS_FN void ps_ms(char *out, float ms)
{
    if (ms >= 999.5f)
        ps_num(out, ms * 0.001f, 1, PSU_S);
    else
        ps_num(out, ms, 0, PSU_MS);
}

/* A knob on a card of the dock, in the model's words (value may point at text: not to be copied). */
struct ps_read {
    const char *label;                          /* its name in the model; 0 = the block's own */
    const char *value;                          /* what the model plays; 0 = the value as the pedal shows it */
    const char *note;                           /* 0, or what holds the value where it is: "min 8 ms" */
    uint8_t dead;                               /* the model does not read the knob */
    uint8_t steps, at;                          /* a knob of a few named values: how many (0: a range), which */
    char text[20];                              /* (value's, when it is worked out) */
};

/* the model's name for Wave's value; 0 = the block's own (Saw, Square, Pulse, Soft) */
static inline const char *ps_wave_name(int model, int wave)
{
    static const char *const pad[PS_WAVES] = { PSW_PAD0, 0, 0, PSW_PAD3 };
    static const char *const strings[PS_WAVES] = { PSW_STR0, 0, 0, PSW_STR3 };
    static const char *const bell[PS_WAVES] = { PSW_BELL0, PSW_BELL1, PSW_BELL2, PSW_BELL3 };
    static const char *const organ[PS_WAVES] = { PSW_ORG0, PSW_ORG1, PSW_ORG2, PSW_ORG3 };
    return model == PS_PAD ? pad[wave] : model == PS_STRINGS ? strings[wave] : model == PS_BELL ? bell[wave]
           : model == PS_ORGAN ? organ[wave] : 0;
}

/* knob `knob` of the knobs k, in the model v was made for from the same knobs */
PS_FN void ps_read(struct ps_read *r, const struct ps_voice *v, const float *k, int knob)
{
    const int m = v->model;
    const float mot = ps_clamp(k[PS_MOTION], 0.0f, 100.0f);
    *r = (struct ps_read){ 0 };
    switch (knob) {
    case PS_MODEL:
        r->steps = PS_MODELS;
        r->at = (uint8_t)m;
        break;
    case PS_WAVE:
        r->dead = m == PS_SUPER;
        r->label = m == PS_STRINGS ? PSW_SECOND : m == PS_BELL ? PSW_RATIO : m == PS_ORGAN ? PSW_DRAWBARS : 0;
        r->value = ps_wave_name(m, v->wave);
        r->steps = PS_WAVES;
        r->at = (uint8_t)v->wave;
        break;
    case PS_SUB:
        r->dead = m == PS_BELL;
        if (m == PS_ORGAN) {
            r->label = PSW_BAR16;
            r->text[0] = '+';
            ps_num(r->text + 1, ps_clamp(k[PS_SUB], 0.0f, 100.0f), 0, PSU_PCT);
            r->value = r->text;
        } else if (m == PS_PAD && v->wave == 3 && k[PS_SUB] < 30.0f) {
            ps_num(r->text, 30.0f, 0, PSU_PCT);
            r->value = r->text;
            r->note = PSW_MIN30;
        }
        break;
    case PS_DETUNE:
        r->dead = m == PS_BELL || m == PS_ORGAN || m == PS_BASS;
        if (m == PS_BRASS || m == PS_SUPER) {
            r->label = m == PS_SUPER ? PSW_SPREAD : 0;
            ps_num(r->text, v->det, 2, PSU_CT);
            r->value = r->text;
        }
        break;
    case PS_CUTOFF:
        if (m == PS_BELL) {
            r->label = PSW_FM;
        } else if (v->filt == PS_F_SUM) {
            r->label = PSW_TONE;
            ps_hz(r->text, v->lpf);
            r->value = r->text;
        } else {
            ps_hz(r->text, PS_CUT_LO * ps_exp2(v->cut));
            r->value = r->text;
        }
        break;
    case PS_RESO:
        r->dead = m == PS_STRINGS || m == PS_BELL || m == PS_ORGAN;
        break;
    case PS_ENV:
        r->dead = m == PS_STRINGS;
        if (m == PS_BELL) {
            r->label = PSW_STRIKE;
        } else if (m == PS_ORGAN) {
            r->label = PSW_PERC;
        } else if (!r->dead) {
            ps_num(r->text, v->env_oct, 1, PSU_OCT);
            r->value = r->text;
        }
        break;
    case PS_DECAY:
        r->dead = m == PS_STRINGS;
        r->label = m == PS_BELL ? PSW_STRIKE_DEC : m == PS_ORGAN ? PSW_PERC_DEC : 0;
        ps_ms(r->text, v->dec_ms);
        r->value = r->text;
        break;
    case PS_ATTACK: {
        const float a = ps_clamp(k[PS_ATTACK], 0.0f, 500.0f);
        ps_ms(r->text, v->att_ms);
        r->value = r->text;
        if (m == PS_LEAD && a < 2.0f)
            r->note = PSW_MIN2;
        else if (m == PS_BRASS && a < 8.0f)
            r->note = PSW_MIN8;
        else if (m == PS_BASS && a < 1.0f)
            r->note = PSW_MIN1;
        else if (m == PS_SUPER && a < 5.0f)
            r->note = PSW_MIN5;
        else if (m == PS_BELL && a > 20.0f)
            r->note = PSW_MAX20;
        else if (m == PS_ORGAN && a > 5.0f)
            r->note = PSW_MAX6;
        break;
    }
    case PS_RELEASE:
        r->label = m == PS_BELL ? PSW_RING : 0;
        ps_ms(r->text, m == PS_BELL ? v->adec_ms : v->rel_ms);
        r->value = r->text;
        break;
    case PS_MOTION:
        r->dead = m == PS_CLASSIC;
        switch (m) {
        case PS_LEAD:
        case PS_BRASS:
            r->label = PSW_VIBRATO;
            ps_num(r->text, mot * (m == PS_LEAD ? 0.30f : 0.16f), 0, PSU_CT);
            break;
        case PS_PAD:
            r->label = PSW_CHORUS;
            ps_num(r->text, mot * 1.4f > 100.0f ? 100.0f : mot * 1.4f, 0, PSU_PCT);
            break;
        case PS_STRINGS:
            r->label = PSW_ENSEMBLE;
            ps_num(r->text, mot * 2.0f > 100.0f ? 100.0f : mot * 2.0f, 0, PSU_PCT);
            break;
        case PS_BELL:
        case PS_SUPER:
            r->label = PSW_CHORUS;
            ps_num(r->text, mot * 0.8f, 0, PSU_PCT);
            break;
        case PS_ORGAN:
            r->label = PSW_ROTARY;
            r->steps = 3;
            r->at = (uint8_t)(v->rotary <= 0.0f ? 0 : v->rotary < 1.0f ? 1 : 2);
            r->value = r->at == 0 ? PSW_STOPPED : r->at == 1 ? PSW_SLOW : PSW_FAST;
            return;
        case PS_BASS:
            r->label = PSW_GRIT;
            return;                             /* its value as the pedal shows it */
        default:
            return;
        }
        r->value = r->text;
        break;
    default:                                    /* Dry, Sustain, Gate, Level: the same in every model */
        break;
    }
}
