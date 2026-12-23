/* The spillover's copy of a chain (chain.h, chain_tail): no hardware, no modules run, so the host tests use it. */
#include "engine/chain.h"

static int is_tail(const struct chain_slot *s)
{
    return (s->menu == MENU_DLY || s->menu == MENU_RVB) && s->enabled && s->status == MODULE_OK;
}

/* chain positions [*pos, *pos + n): from the first tail on (`seen`, also one before them on this path) they are kept */
static int span(const struct chain *c, int *pos, int n, int seen, uint16_t *keep, int *any)
{
    for (int end = *pos + n; *pos < end && *pos < c->count; ++*pos) {
        int i = c->order[*pos];
        if (i < 0 || i >= PRESET_SLOTS)
            continue;
        if (is_tail(&c->slot[i]))
            seen = *any = 1;
        if (seen)
            *keep |= (uint16_t)(1u << i);
    }
    return seen;
}

int chain_tail(const struct chain *c, struct chain *tail)
{
    *tail = *c;
    uint16_t keep = 0;
    int pos = 0, any = 0;
    const struct chain_prog *pg = chain_prog(c);
    if (!pg->n) {                               /* in series: one path */
        span(c, &pos, c->count, 0, &keep, &any);
    } else {
        /* a strand starts with what the one it is split from had, and has what is mixed into it from there on */
        int seen[CHAIN_STRANDS] = { 0 };
        for (int k = 0; k < pg->n; k++) {
            const struct chain_op *op = &pg->op[k];
            if (op->a >= CHAIN_STRANDS || op->b >= CHAIN_STRANDS)
                continue;
            if (op->kind == COP_SRC)
                seen[op->a] = 0;
            else if (op->kind == COP_RUN)
                seen[op->a] = span(c, &pos, op->n, seen[op->a], &keep, &any);
            else if (op->kind == COP_TAP)
                seen[op->b] = seen[op->a];
            else if (op->kind == COP_MIX)
                seen[op->a] |= seen[op->b];
        }
    }
    tail->skip = (uint16_t)~keep;
    tail->watch_from = tail->watch_to = 1.0f;
    for (int i = 0; i < CHAIN_RAMPS; i++)
        if (tail->ramp[i].left)                 /* a knob still moving ends where it was going */
            tail->slot[tail->ramp[i].slot].knobs[tail->ramp[i].knob] = tail->ramp[i].target;
    for (int i = 0; i < CHAIN_RAMPS; i++)
        tail->ramp[i].left = 0;
    return any;
}
