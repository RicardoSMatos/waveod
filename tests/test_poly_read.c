/*
 * Poly Synth's models as its editor shows them (ui/editors/poly_synth_read.h): a knob's name and value in the model
 * playing. What must not move:
 *
 *   - the Model knob: a whole number of 1..8 is that model, anything else Classic (a preset saved before the
 *     models holds anything there);
 *   - a model's own range: Brass makes 15 cents of Detune 24, 8 ms of Attack 0 (and says so), 807 Hz of Cutoff 45;
 *   - a knob as another thing: the bell's Cutoff is its FM amount, the organ's Motion its rotary's three speeds;
 *   - a knob a model does not read is dead, and only those;
 *   - the numbers: whole, tenths, kHz from 1000 Hz, seconds from 1000 ms.
 */
#include "test.h"
#include "ui/editors/poly_synth_read.h"
#include <string.h>

/* the block's defaults */
static void defaults(float *k)
{
    static const float d[PS_KNOBS] = { 0, 0, 0, 10, 30, 40, 60, 300, 5, 150, 60, -60, 0, 0, 50 };
    memcpy(k, d, sizeof d);
}

static struct ps_read rd;

/* knob `knob` of k: its value's text ("" = the pedal's own) */
static const char *value(const float *k, int knob)
{
    struct ps_voice v;
    ps_voice(&v, k);
    ps_read(&rd, &v, k, knob);
    return rd.value ? rd.value : "";
}

static const char *label(const float *k, int knob)
{
    value(k, knob);
    return rd.label ? rd.label : "";
}

static int dead(const float *k, int knob)
{
    value(k, knob);
    return rd.dead;
}

void test_poly_read(void)
{
    float k[PS_KNOBS];
    char t[20];

    /* the numbers */
    ps_num(t, 15.0f, 2, " ct");
    CHECK(strcmp(t, "15 ct") == 0, "%s", t);
    ps_num(t, 15.5f, 2, " ct");
    CHECK(strcmp(t, "15.5 ct") == 0, "%s", t);
    ps_num(t, 0.04f, 1, "");
    CHECK(strcmp(t, "0.0") == 0, "%s", t);
    ps_num(t, -54.6f, 0, " dB");
    CHECK(strcmp(t, "-55 dB") == 0, "%s", t);
    ps_num(t, -0.2f, 0, "");
    CHECK(strcmp(t, "0") == 0, "%s", t);
    ps_hz(t, 999.4f);
    CHECK(strcmp(t, "999 Hz") == 0, "%s", t);
    ps_hz(t, 999.6f);
    CHECK(strcmp(t, "1.0 kHz") == 0, "%s", t);
    ps_hz(t, 16000.0f);
    CHECK(strcmp(t, "16.0 kHz") == 0, "%s", t);
    ps_ms(t, 600.0f);
    CHECK(strcmp(t, "600 ms") == 0, "%s", t);
    ps_ms(t, 1500.0f);
    CHECK(strcmp(t, "1.5 s") == 0, "%s", t);

    /* the Model knob */
    CHECK(ps_model(0.0f) == PS_CLASSIC && ps_model(4.0f) == PS_BRASS && ps_model(8.0f) == PS_SUPER, "models");
    CHECK(ps_model(8.6f) == PS_CLASSIC && ps_model(-3.0f) == PS_CLASSIC && ps_model(1e30f) == PS_CLASSIC, "junk");
    CHECK(ps_model(0.4f) == PS_CLASSIC && ps_model(0.6f) == PS_LEAD, "nearest");

    /* Brass, as the editor's first pictures had it */
    defaults(k);
    k[PS_MODEL] = PS_BRASS;
    k[PS_DETUNE] = 24;
    k[PS_CUTOFF] = 45;
    k[PS_ATTACK] = 0;
    k[PS_DECAY] = 500;
    k[PS_MOTION] = 30;
    CHECK(strcmp(value(k, PS_DETUNE), "15 ct") == 0 && !rd.label, "%s", rd.value);
    CHECK(strcmp(value(k, PS_ATTACK), "8 ms") == 0 && rd.note && strcmp(rd.note, "min 8 ms") == 0, "%s", rd.value);
    CHECK(strcmp(value(k, PS_CUTOFF), "807 Hz") == 0 && !rd.label, "%s", rd.value);
    CHECK(strcmp(value(k, PS_DECAY), "1.0 s") == 0, "%s", rd.value);
    CHECK(strcmp(value(k, PS_ENV), "3.0 oct") == 0, "%s", rd.value);
    CHECK(strcmp(value(k, PS_MOTION), "5 ct") == 0 && strcmp(label(k, PS_MOTION), "Vibrato") == 0, "%s", rd.value);
    CHECK(strcmp(value(k, PS_RELEASE), "150 ms") == 0, "%s", rd.value);
    k[PS_ATTACK] = 20;
    CHECK(strcmp(value(k, PS_ATTACK), "20 ms") == 0 && !rd.note, "%s", rd.value);
    value(k, PS_MODEL);
    CHECK(rd.steps == PS_MODELS && rd.at == PS_BRASS && !rd.value, "model's bar");
    value(k, PS_WAVE);
    CHECK(rd.steps == PS_WAVES && rd.at == 0 && !rd.value && !rd.label, "wave's bar");
    {
        struct ps_voice v;
        ps_voice(&v, k);
        const float held = ps_cut_hz(&v, 0), pick = ps_cut_hz(&v, 1);
        CHECK(held > 2500.0f && held < 2560.0f && pick > 6400.0f && pick < 6500.0f, "held %.0f pick %.0f", held, pick);
    }

    /* Classic: the block's own names and values, but the times; no Motion */
    defaults(k);
    CHECK(value(k, PS_DETUNE)[0] == 0 && value(k, PS_SUB)[0] == 0 && value(k, PS_RESO)[0] == 0, "own values");
    CHECK(strcmp(value(k, PS_CUTOFF), "285 Hz") == 0, "%s", rd.value);
    CHECK(strcmp(value(k, PS_ENV), "3.6 oct") == 0, "%s", rd.value);
    CHECK(strcmp(value(k, PS_ATTACK), "5 ms") == 0 && !rd.note, "%s", rd.value);
    CHECK(dead(k, PS_MOTION), "Classic has no Motion");
    for (int i = 0; i < PS_KNOBS; i++)
        CHECK(i == PS_MOTION || !dead(k, i), "Classic reads knob %d", i);

    /* the bell */
    k[PS_MODEL] = PS_BELL;
    CHECK(strcmp(label(k, PS_CUTOFF), "FM amount") == 0 && !rd.value, "the bell's Cutoff");
    CHECK(strcmp(label(k, PS_WAVE), "Ratio") == 0 && strcmp(value(k, PS_WAVE), "Bell 3.5") == 0, "%s", rd.value);
    CHECK(strcmp(label(k, PS_RELEASE), "Ring") == 0 && strcmp(value(k, PS_RELEASE), "1.0 s") == 0, "%s", rd.value);
    CHECK(strcmp(label(k, PS_ENV), "Strike") == 0 && !rd.value, "the bell's Env Amt");
    CHECK(dead(k, PS_SUB) && dead(k, PS_DETUNE) && dead(k, PS_RESO), "the bell's dead knobs");
    CHECK(!dead(k, PS_DECAY) && !dead(k, PS_MOTION) && !dead(k, PS_WAVE), "the bell's live knobs");
    k[PS_ATTACK] = 100;
    CHECK(strcmp(value(k, PS_ATTACK), "20 ms") == 0 && rd.note && strcmp(rd.note, "max 20 ms") == 0, "%s", rd.value);

    /* the organ */
    defaults(k);
    k[PS_MODEL] = PS_ORGAN;
    k[PS_MOTION] = 30;
    CHECK(strcmp(value(k, PS_MOTION), "Slow") == 0 && rd.steps == 3 && rd.at == 1, "%s", rd.value);
    k[PS_MOTION] = 4;
    CHECK(strcmp(value(k, PS_MOTION), "Stopped") == 0 && rd.at == 0, "%s", rd.value);
    k[PS_MOTION] = 50;
    CHECK(strcmp(value(k, PS_MOTION), "Fast") == 0 && rd.at == 2, "%s", rd.value);
    k[PS_SUB] = 30;
    CHECK(strcmp(label(k, PS_SUB), "16' bar") == 0 && strcmp(value(k, PS_SUB), "+30%") == 0, "%s", rd.value);
    CHECK(strcmp(label(k, PS_CUTOFF), "Tone") == 0 && strcmp(value(k, PS_CUTOFF), "3.2 kHz") == 0, "%s", rd.value);
    CHECK(strcmp(value(k, PS_WAVE), "Full") == 0 && strcmp(label(k, PS_WAVE), "Drawbars") == 0, "%s", rd.value);
    CHECK(strcmp(value(k, PS_ATTACK), "6 ms") == 0 && !rd.note, "%s", rd.value);
    CHECK(dead(k, PS_DETUNE) && dead(k, PS_RESO) && !dead(k, PS_SUB) && !dead(k, PS_ENV), "the organ's knobs");
    {
        struct ps_voice v;
        ps_voice(&v, k);
        CHECK(v.bar[0] > 0.69f && v.bar[0] < 0.71f && v.bar[1] == 1.0f, "the 16' bar %.2f", v.bar[0]);
    }

    /* the others' own readings */
    defaults(k);
    k[PS_MODEL] = PS_STRINGS;
    CHECK(dead(k, PS_RESO) && dead(k, PS_ENV) && dead(k, PS_DECAY) && !dead(k, PS_DETUNE), "the strings' knobs");
    CHECK(strcmp(label(k, PS_WAVE), "Second saw") == 0 && strcmp(value(k, PS_WAVE), "Octave up") == 0, "%s", rd.value);
    CHECK(strcmp(value(k, PS_ATTACK), "60 ms") == 0 && strcmp(value(k, PS_RELEASE), "375 ms") == 0, "%s", rd.value);
    CHECK(strcmp(value(k, PS_MOTION), "100%") == 0 && strcmp(label(k, PS_MOTION), "Ensemble") == 0, "%s", rd.value);
    k[PS_MODEL] = PS_SUPER;
    CHECK(dead(k, PS_WAVE) && strcmp(label(k, PS_DETUNE), "Spread") == 0, "the supersaw's knobs");
    CHECK(strcmp(value(k, PS_DETUNE), "15 ct") == 0, "%s", rd.value);
    k[PS_MODEL] = PS_BASS;
    CHECK(dead(k, PS_DETUNE) && strcmp(label(k, PS_MOTION), "Grit") == 0 && !rd.value, "the bass's knobs");
    CHECK(strcmp(value(k, PS_DECAY), "240 ms") == 0, "%s", rd.value);
    k[PS_MODEL] = PS_PAD;
    k[PS_WAVE] = 3;
    CHECK(strcmp(value(k, PS_SUB), "30%") == 0 && rd.note, "the pad's Soft has a sub");
    CHECK(strcmp(value(k, PS_WAVE), "Soft + sub") == 0, "%s", rd.value);
    CHECK(strcmp(value(k, PS_ATTACK), "70 ms") == 0 && strcmp(value(k, PS_MOTION), "70%") == 0, "%s", rd.value);
    k[PS_MODEL] = PS_LEAD;
    k[PS_ATTACK] = 0;
    CHECK(strcmp(value(k, PS_ATTACK), "2 ms") == 0 && rd.note, "%s", rd.value);
    CHECK(strcmp(value(k, PS_MOTION), "15 ct") == 0, "%s", rd.value);
}
