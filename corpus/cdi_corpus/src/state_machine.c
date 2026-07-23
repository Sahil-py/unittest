#include "state_machine.h"

/* ---- guards and actions: the targets the transition table points at ------------------------- */

static bcn_bool guard_always(const sm_context *ctx)
{
    (void)ctx;
    return BCN_TRUE;
}

static bcn_bool guard_not_faulted(const sm_context *ctx)
{
    return (ctx != 0 && ctx->fault == 0) ? BCN_TRUE : BCN_FALSE;
}

static void action_begin(sm_context *ctx)
{
    if (ctx != 0) {
        ctx->ticks = 0;
    }
}

static void action_tick(sm_context *ctx)
{
    if (ctx != 0) {
        ctx->ticks = ctx->ticks + 1u;
    }
}

static void action_stop(sm_context *ctx)
{
    (void)ctx;   /* no state change beyond the transition target */
}

/* ---- the transition table: an ARRAY of structs holding FUNCTION POINTERS --------------------- */
static const sm_transition k_table[] = {
    { ST_IDLE, EV_START, ST_RUN,  guard_not_faulted, action_begin },
    { ST_RUN,  EV_TICK,  ST_RUN,  guard_always,      action_tick  },
    { ST_RUN,  EV_STOP,  ST_HALT, guard_always,      action_stop  },
    { ST_HALT, EV_RESET, ST_IDLE, guard_always,      action_begin },
};

#define SM_TABLE_LEN (sizeof(k_table) / sizeof(k_table[0]))

/* Initialise context to IDLE. */
void sm_init(sm_context *ctx)
{
    if (ctx == 0) {
        return;
    }
    ctx->current = ST_IDLE;
    ctx->ticks = 0;
    ctx->fault = 0;
}

/* Accessor. */
sm_state sm_state_of(const sm_context *ctx)
{
    if (ctx == 0) {
        return ST_HALT;
    }
    return ctx->current;
}

/* Terminal-state predicate: a switch over the state enum. */
bcn_bool sm_is_terminal(sm_state st)
{
    switch (st) {
        case ST_HALT:
            return BCN_TRUE;
        case ST_IDLE:
        case ST_RUN:
            return BCN_FALSE;
        default:
            return BCN_FALSE;
    }
}

/* Dispatch one event: find a matching row, run its GUARD and ACTION through the function pointers
 * (indirect calls), and move to the target state. Returns the new state. */
sm_state sm_dispatch(sm_context *ctx, sm_event ev)
{
    if (ctx == 0) {
        return ST_HALT;
    }
    for (size_t i = 0; i < SM_TABLE_LEN; ++i) {
        const sm_transition *t = &k_table[i];
        if (t->from == ctx->current && t->on == ev) {
            if (t->guard != 0 && t->guard(ctx) == BCN_FALSE) {   /* indirect call: guard */
                ctx->fault = 1;
                return ctx->current;                              /* guard rejected: no move */
            }
            if (t->action != 0) {
                t->action(ctx);                                   /* indirect call: action */
            }
            ctx->current = t->to;
            return ctx->current;
        }
    }
    return ctx->current;   /* no matching transition: stay */
}

/* Run a sequence of events, counting how many caused a transition. A loop that calls sm_dispatch
 * (direct call), stopping early if the machine reaches a terminal state. */
bcn_u32 sm_run(sm_context *ctx, const sm_event *events, bcn_u16 n)
{
    bcn_u32 moves = 0;
    if (ctx == 0 || events == 0) {
        return 0;
    }
    for (bcn_u16 i = 0; i < n; ++i) {
        sm_state before = ctx->current;
        sm_state after  = sm_dispatch(ctx, events[i]);
        if (after != before) {
            moves = moves + 1u;
        }
        if (sm_is_terminal(after) == BCN_TRUE) {
            break;
        }
    }
    return moves;
}
