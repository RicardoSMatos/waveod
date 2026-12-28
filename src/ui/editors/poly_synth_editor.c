/*
 * Poly Synth's own editor (sdk/wvui.h), for the block with its models. The block has one list of knobs for nine
 * models, and each model makes something else of them (poly_synth_read.h): here the knobs are sorted by what they
 * do to the sound, under the name and with the value they have in the model playing. The edit screen's pills stay
 * on top, "Synth" lit; under them the five parts of the sound, each a tile with what it is set to; then a card for
 * the chosen part; and the dock with that part's knobs.
 *
 *   Sound     Model, Wave, Motion            the nine models as buttons, and what the chosen one is
 *   Osc       Sub, Detune                    two periods of the oscillators (the organ: its drawbars)
 *   Tone      Cutoff, Resonance, Env Amt |   the filter where a held note leaves it and (dashed) where the pick
 *             Decay                          throws it, at C4; the bell: its wave at the pick (dashed) and after
 *   Envelope  Attack, Sustain, Release       the voice's level against the string's own (dashed)
 *   Play      Gate, Dry, Level               where the input's peak starts the notes, and where they end; as the
 *                                            block plays: the input's level on that scale, its voices' notes
 *
 * A knob the model does not read stays on its card under the block's own name, in grey with "Not in <model>"; a part
 * with nothing the model reads has a grey tile.
 *
 * Controls: MENU turns = the part, MENU press = the part's other knobs (Tone has four), knobs 1-3 = the dock's.
 * Touch: a tile = that part, a model's button = that model, "Knobs 1/2" = the other knobs; the cards of the dock as
 * on the edit screen.
 *
 * The drawings are of the settings, not of the sound. Only Play shows the block as it runs, when the block gives
 * its status (blocks/poly_synth_status.h; one built before it had one does not, nor the simulator's, which runs no
 * module): the level and the notes come twenty times a second (live), the level falling no faster than LEVEL_FALL
 * a time so that it can be read. Without a status Play is the Gate's scale alone.
 */
#include "blocks/poly_synth_status.h"
#include "dsp/fmath.h"
#include "sdk/wvui.h"
#include "ui/editors/editors.h"
#include <stddef.h>
#include "ui/sdram_code.h"           /* the editors run from SDRAM, like the screens... */
#include "ui/editors/poly_synth_read.h" /* ... and what this one reads the models with (after it, then) */

_Static_assert(PS_KNOBS == POLY_SYNTH_EDITOR_PARAMS, "the editor's block: every knob of poly_synth_read.h");

enum { PT_SOUND, PT_OSC, PT_TONE, PT_ENV, PT_PLAY, PARTS };
enum { DR_NONE, DR_WAVE, DR_BARS, DR_RESP, DR_FM, DR_LEVEL, DR_GATE };

/* the area: the tiles, the card under them */
#define TILE_W   84
#define TILE_H   40
#define TILE_GAP 9
#define TILE_RING 2                             /* always there (the tile's own colour unless chosen): what is on the
                                                   tile starts this far in */
#define CARD_Y   (TILE_H + WVUI_GAP)
#define CARD_W   (WVUI_W - 2 * WVUI_GUTTER)
#define CARD_H   76
#define IN       4                              /* what is on the card is in a box this far in: clear of its corners */
#define TEXT_W   114
#define PLOT_X   130
#define PLOT_Y   8
#define PLOT_W   316
#define PLOT_H   60
#define MID      (PLOT_H / 2)

/* the models' buttons: five and four */
#define CHIP_X   (10 - IN)
#define CHIP_Y   (6 - IN)
#define CHIP_W   84
#define CHIP_H   24
#define CHIP_DX  88
#define CHIP_DY  27
#define CHIP_ROW 5

#define CURVE_N  120                            /* points of a drawing, over the plot's width */
#define PERIODS  2.0f
#define RESP_TOP 6.0f                           /* a response: +6 dB at the top, 36 dB down the plot */
#define RESP_DB  36.0f
#define LEVEL_S  2.5f                           /* the level's drawing: this long, the note ending here */
#define LEVEL_END 1.7f
#define LEVEL_Y0 (PLOT_H - 6)
#define STRING_S 0.9f                           /* the string's own fall */
#define GATE_LO  (-90.0f)                       /* the Gate's scale */
#define GATE_HI  (-20.0f)
#define LEVEL_FALL 7                            /* the level as the block plays: pixels it falls a time at most (1.5 dB:
                                                   30 dB a second) */
#define NOTE_W   48                             /* a voice's note under the scale */
#define NOTE_H   24
#define NOTE_Y   (PLOT_H - NOTE_H)
#define BAR_W    49                             /* a drawbar */
#define BAR_DX   53
#define BAR_H    40

struct synth_ui {
    wvui_obj *tile[PARTS], *sub[PARTS], *name[PARTS];
    wvui_obj *chips, *about;                    /* Sound */
    wvui_obj *view, *title, *line[2], *more, *more_text, *plot;         /* the other parts */
    int8_t part;
    int8_t page;                                /* Tone: its first three knobs or the other */
    int8_t model;                               /* as the buttons were drawn, + 1 */
    /* the drawing, and what it was computed for */
    int8_t drawn;                               /* the part + 1, 0 = none */
    uint8_t kind;                               /* DR_... */
    uint8_t has;                                /* which of y[] are there (bit i) */
    float key[PS_KNOBS];
    int16_t y[3][CURVE_N];
    int16_t mark[2];                            /* an x: where the note ends; the Gate, where notes end */
    float bar[PS_BARS];
    /* Play as the block plays: its status as it was last drawn */
    uint8_t live;                               /* the block gives one */
    uint8_t sounding;                           /* voices with a note */
    int16_t level_x;                            /* the input's level on the Gate's scale */
    int8_t note[POLY_SYNTH_VOICES];             /* the voices' notes from the lowest (MIDI), -1 = none */
    uint8_t held[POLY_SYNTH_VOICES];            /* ... still on (else ended, falling) */
};

/* the words, each a constant with a name: a text written where it is used goes to the firmware's own memory, not
   with the rest of this file */
static const char W_SOUND[] = "Sound";
static const char W_OSC[] = "Osc";
static const char W_TONE[] = "Tone";
static const char W_ENV[] = "Envelope";
static const char W_PLAY[] = "Play";
static const char W_NONE[] = "";
static const char W_DASH[] = "-";
static const char F_S[] = "%s";
static const char F_NOT[] = "Not in %s";
static const char F_FM[] = "FM %s";
static const char F_GATE[] = "Gate %d";
static const char F_APART[] = "%s apart";
static const char F_SUB[] = "sub %s";
static const char F_BAR16[] = "16' bar %s";
static const char W_NO_SUB[] = "no sub";
static const char W_TWO_SAWS[] = "Two saws";
static const char W_SEVEN[] = "Seven saws";
static const char W_OSCS[] = "Oscillators";
static const char W_LADDER[] = "4-pole filter";
static const char W_SVF[] = "2-pole filter";
static const char W_LOWPASS[] = "Low-pass";
static const char W_ON_SUM[] = "on all the voices";
static const char F_HELD[] = "held %s, pick %s k";
static const char F_RATIO[] = "FM \xC2\xB7 ratio %s";
static const char W_BRIGHT[] = "bright at the pick";
static const char W_LEVEL0[] = "Voice level";
static const char W_LEVEL1[] = "against the";
static const char W_LEVEL2[] = "string's own";
static const char W_GATE0[] = "Gate";
static const char W_GATE1[] = "notes start at it,";
static const char F_GATE2[] = "end %d dB under";
static const char W_LIVE0[] = "Input and notes";
static const char W_LIVE1[] = "as you play";
static const char F_VOICES[] = "%d of %d voices";
static const char F_NOTE[] = "%s%d";
static const char NOTE[12][3] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
static const char W_KNOBS1[] = "Knobs 1/2";
static const char W_KNOBS2[] = "Knobs 2/2";
static const char W_ENDS[] = "note ends";
static const char W_START[] = "starts";
static const char W_END[] = "ends";
static const char W_100[] = "100";
static const char W_1K[] = "1k";
static const char W_10K[] = "10k";
static const char W_DB90[] = "-90";
static const char W_DB60[] = "-60";
static const char W_DB30[] = "-30 dB";
static const char W_R35[] = "3.5";
static const char W_R141[] = "1.41";
static const char W_R1[] = "1";
static const char W_R2[] = "2";
static const char W_FT16[] = "16'";
static const char W_FT8[] = "8'";
static const char W_FT513[] = "5 1/3'";
static const char W_FT4[] = "4'";
static const char W_FT223[] = "2 2/3'";
static const char W_FT2[] = "2'";
static const char W_M0[] = "Classic";
static const char W_M1[] = "Lead";
static const char W_M2[] = "Pad";
static const char W_M3[] = "Strings";
static const char W_M4[] = "Brass";
static const char W_M5[] = "Bell";
static const char W_M6[] = "Organ";
static const char W_M7[] = "Bass";
static const char W_M8[] = "Supersaw";
static const char W_A0[] = "Two oscillators and a sub, a 4-pole filter struck by the pick";
static const char W_A1[] = "Two oscillators, a filter that follows the keys, a late vibrato";
static const char W_A2[] = "A saw over a moving pulse, a soft filter, slow, a chorus";
static const char W_A3[] = "A string machine: saws in octaves, an ensemble";
static const char W_A4[] = "Two saws, a 2-pole filter that swells open, a late vibrato";
static const char W_A5[] = "Two sines, one bending the other (FM), struck by the pick";
static const char W_A6[] = "Drawbars, a percussion struck by the pick, a rotary speaker";
static const char W_A7[] = "An octave under the notes, a driven filter, a short envelope";
static const char W_A8[] = "Seven saws for each note, a filter, a chorus";

static const char *const PART[PARTS] = { W_SOUND, W_OSC, W_TONE, W_ENV, W_PLAY };
static const char *const MODEL[PS_MODELS] = { W_M0, W_M1, W_M2, W_M3, W_M4, W_M5, W_M6, W_M7, W_M8 };
static const char *const ABOUT[PS_MODELS] = { W_A0, W_A1, W_A2, W_A3, W_A4, W_A5, W_A6, W_A7, W_A8 };
static const char *const FEET[PS_BARS] = { W_FT16, W_FT8, W_FT513, W_FT4, W_FT223, W_FT2 };
static const char *const RATIO[PS_WAVES] = { W_R35, W_R141, W_R1, W_R2 };

/* ---------------------------------------------------------------- the sums */

/* an oscillator at p periods: 0 a saw, 1 a square, 2 a pulse pw wide, 3 a triangle */
static float osc(int shape, float pw, float p)
{
    p -= (float)(int)p;
    switch (shape) {
    case 0:  return 2.0f * p - 1.0f;
    case 1:  return p < 0.5f ? 1.0f : -1.0f;
    case 2:  return p < pw ? 1.0f : -1.0f;
    default: return 1.0f - 4.0f * (p < 0.5f ? 0.5f - p : p - 0.5f);
    }
}

static int16_t wave_y(float v, int room)
{
    return (int16_t)((float)MID - v * (float)(MID - room) + 0.5f);
}

/* two periods of the first oscillator, the second (y[1]) and the sub (y[2]) when the model has them */
static void sum_wave(struct synth_ui *s, const struct ps_voice *v)
{
    const int pad = v->model == PS_PAD && v->wave == 0, strings = v->model == PS_STRINGS;
    const int a = strings || v->osc == PS_OSC_SUPER || pad ? 0 : v->wave;
    const int b = strings ? (v->wave == 3 ? 0 : v->wave) : pad ? 2 : a;
    const int has_b = strings || pad || v->osc == PS_OSC_SUPER || v->bmix > 0.0f;
    s->has = (uint8_t)(1 | (has_b ? 2 : 0) | (v->sub > 0.0f ? 4 : 0));
    for (int i = 0; i < CURVE_N; i++) {
        const float p = (float)i * (PERIODS / (CURVE_N - 1));
        s->y[0][i] = wave_y(osc(a, v->pw, p), 4);
        /* the second one a little off the first, as two oscillators drift apart (the pad's pulse is the first's) */
        s->y[1][i] = wave_y(osc(b, pad ? 0.3f : v->pw, pad ? p : p * v->bratio * 1.03f + 0.12f), 8);
        s->y[2][i] = wave_y(osc(1, 0.5f, p * 0.5f) * v->sub, 6);
    }
}

/* a filter's response in dB at w = f / its frequency: four poles and a feedback, two poles, or one pole */
static float filter_db(int filt, float res, float w)
{
    float m2;
    if (filt == PS_F_LADDER) {
        const float a = 1.0f - w * w, b = 2.0f * w, re = a * a - b * b + res, im = 2.0f * a * b;
        m2 = (re * re + im * im) / ((1.0f + res) * (1.0f + res));
    } else if (filt == PS_F_SVF) {
        const float d = 2.0f - 1.8f * res;
        m2 = (1.0f - w * w) * (1.0f - w * w) + d * w * d * w;
    } else {
        m2 = 1.0f + w * w;
    }
    return m2 < 1e-9f ? 90.0f : -4.3429448f * logf(m2);
}

static int16_t resp_y(float db)
{
    const float y = (RESP_TOP - db) * ((float)PLOT_H / RESP_DB);
    return (int16_t)(y < 1.0f ? 1.0f : y > (float)(PLOT_H + 8) ? (float)(PLOT_H + 8) : y + 0.5f);
}

/* 20 Hz to 20 kHz: the filter on a held note, and (y[1]) as the pick throws it open */
static void sum_response(struct synth_ui *s, const struct ps_voice *v)
{
    const int own = v->filt != PS_F_SUM;
    const float held = own ? ps_cut_hz(v, 0) : v->lpf, pick = own ? ps_cut_hz(v, 1) : held;
    s->has = (uint8_t)(1 | (pick > held * 1.01f ? 2 : 0));
    for (int i = 0; i < CURVE_N; i++) {
        const float f = 20.0f * expf((float)i * (6.9077553f / (CURVE_N - 1)));      /* 20 x 1000^(i / (N - 1)) */
        s->y[0][i] = resp_y(filter_db(v->filt, v->res, f / held));
        s->y[1][i] = resp_y(filter_db(v->filt, v->res, f / pick));
    }
}

/* two periods of the bell: once the strike has died down, and (y[1]) at the pick */
static void sum_fm(struct synth_ui *s, const struct ps_voice *v)
{
    const float lo = v->index * 0.3f, hi = v->index * (0.3f + 1.4f * v->ienv);
    s->has = 3;
    for (int i = 0; i < CURVE_N; i++) {
        const float p = 6.2831853f * (float)i * (PERIODS / (CURVE_N - 1)), m = sinf(v->ratio * p);
        s->y[0][i] = wave_y(sinf(p + lo * m), 6);
        s->y[1][i] = wave_y(sinf(p + hi * m), 4);
    }
}

static int16_t level_y(float v)
{
    return (int16_t)((float)LEVEL_Y0 - v * (float)(LEVEL_Y0 - 8) + 0.5f);
}

/* the voice's level over LEVEL_S: its swell, Sustain holding it up while the string (y[1]) dies away, its fall once
   the note ends. A struck sound (the bell) dies by itself instead. */
static void sum_level(struct synth_ui *s, const struct ps_voice *v, float sustain)
{
    const float att = (v->att_ms > 2.0f ? v->att_ms : 2.0f) * 0.001f, rel = v->rel_ms * 0.001f;
    const float keep = 1.0f - ps_clamp(sustain * 0.01f, 0.0f, 1.0f);
    const float fall = v->adec_ms > 0.0f ? v->adec_ms * 0.001f : STRING_S / (keep > 0.08f ? keep : 0.08f);
    float last = 0.0f;
    s->has = 3;
    s->mark[0] = (int16_t)((float)PLOT_W * (LEVEL_END / LEVEL_S) + 0.5f);
    for (int i = 0; i < CURVE_N; i++) {
        const float t = (float)i * (LEVEL_S / (CURVE_N - 1));
        float voice;
        if (t < LEVEL_END)
            voice = last = expf(-t / fall) * (1.0f - expf(-t / att));
        else
            voice = last * expf(-(t - LEVEL_END) / rel);
        s->y[0][i] = level_y(voice);
        s->y[1][i] = level_y(t >= LEVEL_END ? 0.0f : t < 0.01f ? t * 100.0f : expf(-t / STRING_S));
    }
}

static int16_t gate_x(float db)
{
    return (int16_t)((db - GATE_LO) * ((float)PLOT_W / (GATE_HI - GATE_LO)) + 0.5f);
}

/* What the block shows of itself now, for Play: the input's level on the Gate's scale, the notes its voices play
   from the lowest. 1 = no longer what was last drawn. No status (the block gives none, or of another version):
   not live, and nothing of it is drawn. */
static int take_status(struct synth_ui *s, const struct wvui *ui)
{
    struct poly_synth_status st;
    int8_t note[POLY_SYNTH_VOICES];
    uint8_t held[POLY_SYNTH_VOICES];
    int16_t x = 0;
    int n = 0;
    const int got = ui->status(&st, sizeof st);
    const int live = got >= (int)sizeof st && st.version == POLY_SYNTH_STATUS;
    if (live) {
        /* 20 log10: 8.6859 ln */
        x = gate_x(ps_clamp(st.level > 1e-6f ? 8.6858896f * logf(st.level) : GATE_LO, GATE_LO, GATE_HI));
        if (s->live && x < s->level_x - LEVEL_FALL)
            x = (int16_t)(s->level_x - LEVEL_FALL);
        for (int i = 0; i < st.voices && i < POLY_SYNTH_VOICES; i++) {
            if (st.state[i] == PSV_FREE || st.note[i] < 0)
                continue;
            int at = n++;                       /* in its place from the lowest */
            for (; at > 0 && note[at - 1] > st.note[i]; at--) {
                note[at] = note[at - 1];
                held[at] = held[at - 1];
            }
            note[at] = st.note[i];
            held[at] = st.state[i] == PSV_HELD;
        }
    }
    for (int i = n; i < POLY_SYNTH_VOICES; i++) {
        note[i] = -1;
        held[i] = 0;
    }
    int changed = live != s->live || x != s->level_x;
    for (int i = 0; i < POLY_SYNTH_VOICES; i++) {
        changed = changed || note[i] != s->note[i] || held[i] != s->held[i];
        s->note[i] = note[i];
        s->held[i] = held[i];
    }
    s->live = (uint8_t)live;
    s->sounding = (uint8_t)n;
    s->level_x = x;
    return changed;
}

/* the drawing of the part shown, computed again when a knob or the part changed */
static void compute(struct synth_ui *s, const struct wvui *ui, const struct ps_voice *v, const float *k)
{
    int same = s->drawn == s->part + 1;
    for (int i = 0; i < PS_KNOBS; i++) {
        same = same && k[i] == s->key[i];
        s->key[i] = k[i];
    }
    if (same)
        return;
    s->drawn = (int8_t)(s->part + 1);
    s->has = 0;
    switch (s->part) {
    case PT_OSC:
        if (v->osc == PS_OSC_FM) {
            s->kind = DR_NONE;
        } else if (v->osc == PS_OSC_ORGAN) {
            s->kind = DR_BARS;
            for (int i = 0; i < PS_BARS; i++)
                s->bar[i] = v->bar[i];
        } else {
            s->kind = DR_WAVE;
            sum_wave(s, v);
        }
        break;
    case PT_TONE:
        if (v->filt == PS_F_FM) {
            s->kind = DR_FM;
            sum_fm(s, v);
        } else {
            s->kind = DR_RESP;
            sum_response(s, v);
        }
        break;
    case PT_ENV:
        s->kind = DR_LEVEL;
        sum_level(s, v, k[PS_SUSTAIN]);
        break;
    case PT_PLAY:
        s->kind = DR_GATE;
        s->mark[0] = gate_x(ps_clamp(k[PS_GATE], GATE_LO, -30.0f));
        s->mark[1] = gate_x(ps_clamp(k[PS_GATE], GATE_LO, -30.0f) - (float)PS_GATE_END);
        break;
    default:
        s->kind = DR_NONE;
        return;                                 /* Sound: the buttons, no drawing */
    }
    ui->redraw(s->plot);
}

/* ---------------------------------------------------------------- drawing */

/* a curve in dashes: every other pair of its pieces */
static void dashed(const struct wvui *ui, wvui_gfx *g, const int16_t *y, uint32_t colour)
{
    for (int i = 0; i + 1 < CURVE_N; i++)
        if (!(i & 2))
            ui->line(g, (PLOT_W - 1) * i / (CURVE_N - 1), y[i], (PLOT_W - 1) * (i + 1) / (CURVE_N - 1), y[i + 1], 1,
                     colour);
}

static void word_at(const struct wvui *ui, wvui_gfx *g, int x, int y, const char *text, uint32_t colour)
{
    ui->word(g, x, y, ui->text_width(text, WVUI_F_LABEL), text, WVUI_F_LABEL, colour);
}

static void draw_plot(void *state, const struct wvui *ui, wvui_gfx *g, int w, int h)
{
    const struct synth_ui *s = state;
    const int lh = ui->line_height(WVUI_F_LABEL);
    (void)w; (void)h;
    if (!s->drawn)
        return;
    switch (s->kind) {
    case DR_WAVE:
        ui->line(g, 0, MID, PLOT_W - 1, MID, 1, WVUI_C_EDGE);
        if (s->has & 4)
            dashed(ui, g, s->y[2], WVUI_C_FAINT);
        if (s->has & 2)
            ui->curve(g, 0, s->y[1], CURVE_N, PLOT_W, 1, WVUI_C_MID);
        ui->curve(g, 0, s->y[0], CURVE_N, PLOT_W, 2, WVUI_C_BLOCK);
        break;
    case DR_BARS:
        for (int i = 0; i < PS_BARS; i++) {
            const float v = s->bar[i] > 1.0f ? 1.0f : s->bar[i];
            const int x = i * BAR_DX, fill = (int)(v * (float)BAR_H + 0.5f);
            ui->fill(g, x, 0, BAR_W, BAR_H, 6, WVUI_C_DEEP);
            if (fill >= 4)
                ui->fill(g, x, BAR_H - fill, BAR_W, fill, fill < 12 ? fill / 2 : 6, WVUI_C_BLOCK);
            ui->word(g, x, PLOT_H - lh, BAR_W, FEET[i], WVUI_F_LABEL, v > 0.0f ? WVUI_C_PRIMARY : WVUI_C_QUIET);
        }
        break;
    case DR_RESP: {
        static const char *const names[3] = { W_100, W_1K, W_10K };
        for (int i = 0; i < 3; i++) {
            /* log10(f / 20) / 3 of the width: 0.2330, 0.5663, 0.8997 */
            const int x = (int)((float)PLOT_W * (0.23299f + 0.33333f * (float)i) + 0.5f);
            ui->line(g, x, 0, x, PLOT_H - 1, 1, WVUI_C_DEEP);
            word_at(ui, g, x + 4, PLOT_H - lh, names[i], WVUI_C_SECOND);
        }
        if (s->has & 2)
            dashed(ui, g, s->y[1], WVUI_C_MID);
        ui->curve(g, 0, s->y[0], CURVE_N, PLOT_W, 2, WVUI_C_BLOCK);
        break;
    }
    case DR_FM:
        ui->line(g, 0, MID, PLOT_W - 1, MID, 1, WVUI_C_EDGE);
        dashed(ui, g, s->y[1], WVUI_C_MID);
        ui->curve(g, 0, s->y[0], CURVE_N, PLOT_W, 2, WVUI_C_BLOCK);
        break;
    case DR_LEVEL:
        ui->line(g, 0, LEVEL_Y0, PLOT_W - 1, LEVEL_Y0, 1, WVUI_C_EDGE);
        ui->line(g, s->mark[0], 4, s->mark[0], LEVEL_Y0, 1, WVUI_C_DEEP);
        word_at(ui, g, s->mark[0] + 5, 2, W_ENDS, WVUI_C_SECOND);
        dashed(ui, g, s->y[1], WVUI_C_MID);
        ui->curve(g, 0, s->y[0], CURVE_N, PLOT_W, 2, WVUI_C_BLOCK);
        break;
    case DR_GATE: {
        /* the scale of the input's peak: lit from where notes start (as the block plays: as far as the input's
           level); the marks of where they start and end */
        static const char *const names[3] = { W_DB90, W_DB60, W_DB30 };
        const int start = s->mark[0], end = s->mark[1], we = ui->text_width(W_END, WVUI_F_LABEL);
        ui->fill(g, 0, 20, PLOT_W, 8, 4, WVUI_C_DEEP);
        if (!s->live)
            ui->fill(g, start, 20, PLOT_W - start, 8, 4, WVUI_C_BLOCK_DIM);
        else if (s->level_x >= 8)
            ui->fill(g, 0, 20, s->level_x, 8, 4, WVUI_C_LEVEL);
        if (end >= 0) {
            ui->fill(g, end, 16, 2, 16, 1, WVUI_C_MID);
            if (end - 4 - we >= 0)
                word_at(ui, g, end - 4 - we, 0, W_END, WVUI_C_SECOND);
        }
        ui->fill(g, start, 16, 2, 16, 1, WVUI_C_BLOCK);
        word_at(ui, g, start + 6, 0, W_START, WVUI_C_BLOCK);
        if (s->live) {                          /* the voices' notes in the place of the scale's numbers */
            const int th = ui->line_height(WVUI_F_TAG);
            for (int i = 0; i < POLY_SYNTH_VOICES; i++) {
                const int x = i * (PLOT_W - NOTE_W) / (POLY_SYNTH_VOICES - 1), on = s->note[i] >= 0;
                char name[8];
                if (on)
                    ui->format(name, sizeof name, F_NOTE, NOTE[s->note[i] % 12], s->note[i] / 12 - 1);
                ui->fill(g, x, NOTE_Y, NOTE_W, NOTE_H, 8, on && s->held[i] ? WVUI_C_BLOCK_DIM : WVUI_C_SURFACE);
                ui->word(g, x, NOTE_Y + (NOTE_H - th) / 2, NOTE_W, on ? name : W_DASH, WVUI_F_TAG,
                         !on ? WVUI_C_QUIET : s->held[i] ? WVUI_C_BLOCK : WVUI_C_SECOND);
            }
            break;
        }
        for (int i = 0; i < 3; i++) {
            const int x = gate_x(-90.0f + 30.0f * (float)i);
            ui->line(g, x, 34, x, 38, 1, WVUI_C_EDGE);
            word_at(ui, g, i == 2 ? x - ui->text_width(names[i], WVUI_F_LABEL) / 2 : x + (i ? -12 : 0), PLOT_H - lh,
                    names[i], WVUI_C_SECOND);
        }
        break;
    }
    default:                                    /* nothing of this part is read: its axis, off */
        ui->line(g, 0, MID, PLOT_W - 1, MID, 1, WVUI_C_DEEP);
        break;
    }
}

/* the models' buttons, the one playing lit */
static void draw_chips(void *state, const struct wvui *ui, wvui_gfx *g, int w, int h)
{
    const struct synth_ui *s = state;
    const int lh = ui->line_height(WVUI_F_TAG);
    (void)w; (void)h;
    for (int i = 0; i < PS_MODELS; i++) {
        const int x = CHIP_X + (i % CHIP_ROW) * CHIP_DX, y = CHIP_Y + (i / CHIP_ROW) * CHIP_DY, on = i == s->model - 1;
        ui->fill(g, x, y, CHIP_W, CHIP_H, CHIP_H / 2, on ? WVUI_C_BLOCK : WVUI_C_SURFACE);
        ui->word(g, x, y + (CHIP_H - lh) / 2, CHIP_W, MODEL[i], WVUI_F_TAG, on ? WVUI_C_BG : WVUI_C_PRIMARY);
    }
}

/* the other knobs' button: its arrow, right of its text */
static void draw_more(void *state, const struct wvui *ui, wvui_gfx *g, int w, int h)
{
    (void)state;
    ui->line(g, w - 15, h / 2 - 4, w - 11, h / 2, 2, WVUI_C_SECOND);
    ui->line(g, w - 11, h / 2, w - 15, h / 2 + 4, 2, WVUI_C_SECOND);
}

/* ---------------------------------------------------------------- the screen */

static void on_tile(void *state, const struct wvui *ui, const struct wvui_touch *t)
{
    struct synth_ui *s = state;
    if (t->kind != WVUI_TAP || s->part == t->tag)
        return;
    s->part = (int8_t)t->tag;
    s->page = 0;
    ui->changed();
}

static void on_chips(void *state, const struct wvui *ui, const struct wvui_touch *t)
{
    (void)state;
    const int x = t->x - CHIP_X, y = t->y - CHIP_Y;
    if (t->kind != WVUI_TAP || x < 0 || y < 0)
        return;
    const int col = x / CHIP_DX, row = y / CHIP_DY, i = row * CHIP_ROW + col;
    if (col < CHIP_ROW && x % CHIP_DX < CHIP_W && y % CHIP_DY < CHIP_H && i < PS_MODELS)
        ui->set(PS_MODEL, (float)i);
}

static void on_more(void *state, const struct wvui *ui, const struct wvui_touch *t)
{
    struct synth_ui *s = state;
    if (t->kind != WVUI_TAP)
        return;
    s->page = !s->page;
    ui->changed();
}

static void create(void *state, const struct wvui *ui, int w, int h)
{
    struct synth_ui *s = state;
    (void)w; (void)h;
    for (int i = 0; i < PARTS; i++) {
        const int x = WVUI_GUTTER + i * (TILE_W + TILE_GAP);
        s->tile[i] = ui->box(0, x, 0, TILE_W, TILE_H, WVUI_C_SURFACE, WVUI_R_TILE);
        s->name[i] = ui->label(s->tile[i], 8 - TILE_RING, 3 - TILE_RING, TILE_W - 16, WVUI_F_TAG, WVUI_C_PRIMARY);
        ui->text(s->name[i], PART[i]);
        s->sub[i] = ui->label(s->tile[i], 8 - TILE_RING, 20 - TILE_RING, TILE_W - 12, WVUI_F_LABEL, WVUI_C_SECOND);
        ui->on_touch(s->tile[i], on_tile, i);
        if (i + 1 < PARTS)                      /* the tiles are one sound: joined */
            ui->box(0, x + TILE_W, TILE_H / 2 - 1, TILE_GAP, 2, WVUI_C_EDGE, WVUI_R_NONE);
    }
    wvui_obj *card = ui->box(0, WVUI_GUTTER, CARD_Y, CARD_W, CARD_H, WVUI_C_SUNK, WVUI_R_CARD);

    s->chips = ui->box(card, IN, IN, CARD_W - 2 * IN, CARD_H - 2 * IN, WVUI_C_SUNK, WVUI_R_NONE);
    s->about = ui->label(s->chips, 10 - IN, 58 - IN, CARD_W - 20, WVUI_F_LABEL, WVUI_C_SECOND);
    ui->on_draw(s->chips, draw_chips);
    ui->on_touch(s->chips, on_chips, 0);

    s->view = ui->box(card, IN, IN, CARD_W - 2 * IN, CARD_H - 2 * IN, WVUI_C_SUNK, WVUI_R_NONE);
    s->title = ui->label(s->view, 10 - IN, 8 - IN, TEXT_W, WVUI_F_LABEL, WVUI_C_PRIMARY);
    s->line[0] = ui->label(s->view, 10 - IN, 25 - IN, TEXT_W, WVUI_F_LABEL, WVUI_C_SECOND);
    s->line[1] = ui->label(s->view, 10 - IN, 41 - IN, TEXT_W, WVUI_F_LABEL, WVUI_C_SECOND);
    s->more = ui->box(s->view, 10 - IN, CARD_H - 8 - 26 - IN, 96, 26, WVUI_C_SURFACE, WVUI_R_CARD);
    s->more_text = ui->label(s->more, 10, WVUI_CENTER, 0, WVUI_F_LABEL, WVUI_C_PRIMARY);
    ui->on_draw(s->more, draw_more);
    ui->on_touch(s->more, on_more, 0);
    s->plot = ui->box(s->view, PLOT_X - IN, PLOT_Y - IN, PLOT_W, PLOT_H, WVUI_C_SUNK, WVUI_R_NONE);
    ui->on_draw(s->plot, draw_plot);
    s->model = 0;                               /* (made again: drawn again) */
    s->drawn = 0;
}

/* knob `knob` on card `cell` of the dock, as the model reads it; < 0: an empty card */
static void knob_card(const struct wvui *ui, int cell, int knob, const struct ps_voice *v, const float *k, const char *not_in)
{
    struct ps_read r;
    if (knob < 0) {
        ui->dock_param(cell, -1, WVUI_VALUE, 0);
        return;
    }
    ps_read(&r, v, k, knob);
    if (r.dead)
        ui->dock_param_as(cell, knob, 0, W_DASH, not_in, 0, 0, 1);
    else
        ui->dock_param_as(cell, knob, r.label, r.value, r.note, r.steps, r.at, 0);
}

static void refresh(void *state, const struct wvui *ui)
{
    struct synth_ui *s = state;
    struct wvui_param p[PS_KNOBS];
    struct ps_voice v;
    struct ps_read r;
    float k[PS_KNOBS];
    char text[PARTS][32], not_in[24], a[12], b[12];
    for (int i = 0; i < PS_KNOBS; i++) {
        if (ui->param(i, &p[i]) != 0)
            return;                             /* not this block's list */
        k[i] = p[i].value;
    }
    ps_voice(&v, k);
    const char *wave = ps_wave_name(v.model, v.wave);
    if (!wave)
        wave = p[PS_WAVE].text;
    const int no_osc = v.osc == PS_OSC_FM;      /* neither Sub nor Detune is read */
    ui->format(not_in, sizeof not_in, F_NOT, MODEL[v.model]);

    /* the tiles: what each part is set to */
    ui->format(text[PT_SOUND], sizeof text[0], F_S, MODEL[v.model]);
    if (no_osc) {
        ui->format(text[PT_OSC], sizeof text[0], F_S, not_in);
    } else if (v.osc == PS_OSC_SUPER) {
        ps_read(&r, &v, k, PS_DETUNE);
        ui->format(text[PT_OSC], sizeof text[0], F_S, r.value);
    } else {
        ui->format(text[PT_OSC], sizeof text[0], F_S, wave);
    }
    ps_read(&r, &v, k, PS_CUTOFF);
    ui->format(text[PT_TONE], sizeof text[0], r.value ? F_S : F_FM, r.value ? r.value : p[PS_CUTOFF].text);
    ps_read(&r, &v, k, PS_ATTACK);
    ui->format(text[PT_ENV], sizeof text[0], F_S, r.value);
    ui->format(text[PT_PLAY], sizeof text[0], F_GATE, (int)(k[PS_GATE] < 0.0f ? k[PS_GATE] - 0.5f : k[PS_GATE] + 0.5f));
    for (int i = 0; i < PARTS; i++) {
        const int on = i == s->part, out = i == PT_OSC && no_osc;
        const uint32_t ground = out ? WVUI_C_SUNK : on ? WVUI_C_BLOCK_DIM : WVUI_C_SURFACE;
        ui->colour(s->tile[i], ground);
        ui->ring(s->tile[i], TILE_RING, !on ? ground : out ? WVUI_C_MID : WVUI_C_BLOCK);
        ui->colour(s->name[i], out ? WVUI_C_QUIET : WVUI_C_PRIMARY);
        ui->colour(s->sub[i], out ? WVUI_C_QUIET : on ? WVUI_C_BLOCK : WVUI_C_SECOND);
        ui->text(s->sub[i], text[i]);
    }

    /* the card and the dock: the part's knobs */
    const char *title = W_NONE, *l0 = W_NONE, *l1 = W_NONE;
    int more = 0, grey = 0, again = 0;
    switch (s->part) {
    case PT_SOUND:
        knob_card(ui, 0, PS_MODEL, &v, k, not_in);
        knob_card(ui, 1, PS_WAVE, &v, k, not_in);
        knob_card(ui, 2, PS_MOTION, &v, k, not_in);
        ui->text(s->about, ABOUT[v.model]);
        if (s->model != v.model + 1) {
            s->model = (int8_t)(v.model + 1);
            ui->redraw(s->chips);
        }
        break;
    case PT_OSC:
        title = wave;
        if (no_osc) {
            title = W_OSCS;
            l0 = not_in;
            grey = 1;
        } else if (v.osc == PS_OSC_ORGAN) {
            title = PSW_DRAWBARS;
            l0 = wave;
            if (k[PS_SUB] > 0.0f) {
                ps_read(&r, &v, k, PS_SUB);
                ui->format(text[1], sizeof text[0], F_BAR16, r.value);
                l1 = text[1];
            }
        } else {
            if (v.model == PS_STRINGS) {
                title = W_TWO_SAWS;
                l0 = wave;
            } else {
                ps_read(&r, &v, k, PS_DETUNE);
                if (v.osc == PS_OSC_SUPER)
                    title = W_SEVEN;
                if (!r.dead && v.det > 0.0f) {
                    ui->format(text[0], sizeof text[0], F_APART, r.value ? r.value : p[PS_DETUNE].text);
                    l0 = text[0];
                }
            }
            if (v.sub > 0.0f) {
                ps_read(&r, &v, k, PS_SUB);
                ui->format(text[1], sizeof text[0], F_SUB, r.value ? r.value : p[PS_SUB].text);
                l1 = text[1];
            } else {
                l1 = W_NO_SUB;
            }
        }
        knob_card(ui, 0, PS_SUB, &v, k, not_in);
        knob_card(ui, 1, PS_DETUNE, &v, k, not_in);
        knob_card(ui, 2, -1, &v, k, not_in);
        break;
    case PT_TONE:
        if (v.filt == PS_F_FM) {
            ui->format(text[0], sizeof text[0], F_RATIO, RATIO[v.wave]);
            title = text[0];
            l0 = W_BRIGHT;
        } else if (v.filt == PS_F_SUM) {
            title = W_LOWPASS;
            l0 = W_ON_SUM;
        } else {
            ps_num(a, ps_cut_hz(&v, 0) * 0.001f, 1, W_NONE);
            ps_num(b, ps_cut_hz(&v, 1) * 0.001f, 1, W_NONE);
            ui->format(text[0], sizeof text[0], F_HELD, a, b);
            title = v.filt == PS_F_SVF ? W_SVF : W_LADDER;
            l0 = text[0];
        }
        more = 1;
        knob_card(ui, 0, s->page ? PS_DECAY : PS_CUTOFF, &v, k, not_in);
        knob_card(ui, 1, s->page ? -1 : PS_RESO, &v, k, not_in);
        knob_card(ui, 2, s->page ? -1 : PS_ENV, &v, k, not_in);
        break;
    case PT_ENV:
        title = W_LEVEL0;
        l0 = W_LEVEL1;
        l1 = W_LEVEL2;
        knob_card(ui, 0, PS_ATTACK, &v, k, not_in);
        knob_card(ui, 1, PS_SUSTAIN, &v, k, not_in);
        knob_card(ui, 2, PS_RELEASE, &v, k, not_in);
        break;
    default:
        again = take_status(s, ui);
        if (s->live) {
            ui->format(text[1], sizeof text[0], F_VOICES, s->sounding, POLY_SYNTH_VOICES);
            title = W_LIVE0;
            l0 = W_LIVE1;
        } else {
            ui->format(text[1], sizeof text[0], F_GATE2, PS_GATE_END);
            title = W_GATE0;
            l0 = W_GATE1;
        }
        l1 = text[1];
        knob_card(ui, 0, PS_GATE, &v, k, not_in);
        knob_card(ui, 1, PS_DRY, &v, k, not_in);
        knob_card(ui, 2, PS_LEVEL, &v, k, not_in);
        break;
    }
    ui->show(s->chips, s->part == PT_SOUND);
    ui->show(s->view, s->part != PT_SOUND);
    ui->text(s->title, title);
    ui->colour(s->title, grey ? WVUI_C_QUIET : WVUI_C_PRIMARY);
    ui->text(s->line[0], l0);
    ui->text(s->line[1], more ? W_NONE : l1);
    ui->show(s->more, more);
    if (more)
        ui->text(s->more_text, s->page ? W_KNOBS2 : W_KNOBS1);
    compute(s, ui, &v, k);
    if (again)
        ui->redraw(s->plot);
}

/* Play as the block plays: its level and notes, drawn again when they are no longer what is drawn */
static void live(void *state, const struct wvui *ui)
{
    struct synth_ui *s = state;
    char text[32];
    if (s->part != PT_PLAY)
        return;
    const int was = s->live, sounding = s->sounding;
    if (!take_status(s, ui))
        return;
    ui->redraw(s->plot);
    if (was != s->live) {                       /* the card's words are others too: refresh */
        ui->changed();
    } else if (sounding != s->sounding) {
        ui->format(text, sizeof text, F_VOICES, s->sounding, POLY_SYNTH_VOICES);
        ui->text(s->line[1], text);
    }
}

static int input(void *state, const struct wvui *ui, const struct wvui_input *in)
{
    struct synth_ui *s = state;
    if (in->control != WVUI_MENU)
        return 0;                               /* the knobs and EFX: the firmware's */
    if (in->kind == WVUI_TURN) {
        s->part = (int8_t)(((s->part + in->delta) % PARTS + PARTS) % PARTS);
        s->page = 0;
    } else if (s->part == PT_TONE) {
        s->page = !s->page;
    }
    ui->changed();
    return 1;
}

const struct wvui_editor poly_synth_editor = {
    WVUI_EDITOR, .state_size = sizeof(struct synth_ui), .flags = WVUI_PILLS,
    .create = create, .refresh = refresh, .input = input, .live = live,
};
