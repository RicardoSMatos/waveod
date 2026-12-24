/* The routing's steps (chain.h, struct chain_prog) on one audio block. No hardware and no modules here: the
   blocks of a strand are run by the caller's `span`, so the host tests run this with blocks of their own. */
#include "engine/chain.h"
#include "engine/level_taps.h"
#include "platform/audio.h"
#include <string.h>

void chain_set_prog(struct chain *c, const struct chain_prog *p)
{
    int next = (c->prog_cur ^ 1) & 1;       /* the interrupt keeps the one in use until it is switched, whole */
    c->prog[next] = *p;
    if (c->prog[next].n > CHAIN_OPS)
        c->prog[next].n = 0;
    c->prog_cur = (uint8_t)next;
}

/* one side of a strand into one side of the outputs: the first to come is written, the others are added (a
   gain of 0 leaves it alone, so dual L / R is each row's own side and nothing else) */
static void to_out(float *out, const float *x, float g, int n, int *wrote)
{
    if (g == 0.0f)
        return;
    if (!*wrote)
        for (int i = 0; i < n; i += 2)
            out[i] = x[i] * g;
    else
        for (int i = 0; i < n; i += 2)
            out[i] += x[i] * g;
    *wrote = 1;
}

/* Every strand in a buffer of its own, `io` kept as the guitar input until the end, when it takes what went to
   the outputs. A strand's blocks key on the input it started from. */
void chain_prog_run(const struct chain_prog *pg, float *io, float *aux, float **extra, int frames,
                    chain_span_fn span, void *ctx)
{
    static float lane[CHAIN_STRANDS][2 * AUDIO_FRAMES], out[2 * AUDIO_FRAMES];
    int n = 2 * (frames < AUDIO_FRAMES ? frames : AUDIO_FRAMES), wrote[2] = { 0, 0 };
    int lv = level_taps_on(), mixes = 0;    /* the Levels screen: the merges and what goes to the outputs */
    /* with the FX return feeding a row of its own, the guitar's rows key on the guitar alone */
    float *key_in = pg->sources & (1u << CSRC_RTN) ? io : aux, *key[CHAIN_STRANDS] = { key_in, key_in, key_in };
    for (int k = 0; k < pg->n && k < CHAIN_OPS; k++) {
        const struct chain_op *op = &pg->op[k];
        if (op->a >= CHAIN_STRANDS || op->b >= CHAIN_STRANDS)
            continue;
        float *a = lane[op->a], *b = lane[op->b];
        const float *g = op->g;
        switch (op->kind) {
        case COP_SRC: {
            float *src = op->b == CSRC_RTN ? extra[1] : op->b == CSRC_AUX ? extra[2] : io;
            key[op->a] = op->b == CSRC_IN || !src ? key_in : src;
            if (!src)
                memset(a, 0, sizeof(float) * (unsigned)n);
            else
                for (int i = 0; i < n; i++)
                    a[i] = src[i] * g[0];
            break;
        }
        case COP_RUN:
            span(ctx, op->n, a, key[op->a]);
            break;
        case COP_TAP:
            for (int i = 0; i < n; i++) {
                float x = a[i];
                a[i] = x * g[0];
                b[i] = x * g[1];
            }
            key[op->b] = key[op->a];
            break;
        case COP_MIX: {
            float before = lv ? level_energy(a, n) + level_energy(b, n) : 0.0f;
            for (int i = 0; i < n; i += 2) {
                float al = a[i], ar = a[i + 1], bl = b[i], br = b[i + 1];
                a[i] = al * g[0] + bl * g[2];
                a[i + 1] = ar * g[1] + br * g[3];
            }
            if (lv)
                level_taps_mix(mixes, before, level_energy(a, n));
            mixes++;
            break;
        }
        case COP_OUT:
            if (lv)                         /* the sides this row keeps, before its level and pan */
                level_taps_outs(a, n, g[0] != 0.0f, g[1] != 0.0f);
            to_out(out, a, g[0], n, &wrote[0]);
            to_out(out + 1, a + 1, g[1], n, &wrote[1]);
            break;
        case COP_SND:
            for (int i = 0; i < n; i += 2) {
                float m = (a[i] + a[i + 1]) * 0.5f * g[0];
                extra[0][i] += m;
                extra[0][i + 1] += m;
            }
            break;
        default:
            break;
        }
    }
    for (int side = 0; side < 2; side++)
        if (wrote[side])
            for (int i = side; i < n; i += 2)
                io[i] = out[i];
        else
            for (int i = side; i < n; i += 2)
                io[i] = 0.0f;
}
