/* state_machine.h - a small finite state machine driven by a transition table.
 *
 * Exercises: an enum of states/events, a table (array) of structs each holding two FUNCTION
 * POINTERS (guard + action), INDIRECT dispatch through those pointers, and a switch over events.
 */
#ifndef BEACON_STATE_MACHINE_H
#define BEACON_STATE_MACHINE_H

#include "beacon_types.h"

typedef enum {
    ST_IDLE = 0,
    ST_RUN  = 1,
    ST_HALT = 2,
    ST_COUNT = 3
} sm_state;

typedef enum {
    EV_START = 0,
    EV_STOP  = 1,
    EV_TICK  = 2,
    EV_RESET = 3
} sm_event;

typedef struct {
    sm_state current;
    bcn_u32  ticks;
    bcn_u8   fault;
} sm_context;

/* Function pointer types used by the transition table. */
typedef bcn_bool (*sm_guard)(const sm_context *ctx);
typedef void     (*sm_action)(sm_context *ctx);

typedef struct {
    sm_state  from;
    sm_event  on;
    sm_state  to;
    sm_guard  guard;    /* function pointer member */
    sm_action action;   /* function pointer member */
} sm_transition;

void     sm_init(sm_context *ctx);
sm_state sm_state_of(const sm_context *ctx);
bcn_bool sm_is_terminal(sm_state st);
sm_state sm_dispatch(sm_context *ctx, sm_event ev);
bcn_u32  sm_run(sm_context *ctx, const sm_event *events, bcn_u16 n);

#endif /* BEACON_STATE_MACHINE_H */
