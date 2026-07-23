/* command.h - an opcode-dispatched command processor.
 *
 * Exercises: an enum used to INDEX a dispatch table (array of function pointers), indirect calls
 * through that table, a default/error path, and a file-scope RW counter global.
 */
#ifndef BEACON_COMMAND_H
#define BEACON_COMMAND_H

#include "beacon_types.h"

typedef enum {
    CMD_NOP   = 0,
    CMD_SET   = 1,
    CMD_ADD   = 2,
    CMD_CLEAR = 3,
    CMD_COUNT = 4
} cmd_opcode;

typedef struct {
    cmd_opcode op;
    bcn_i32    arg;
} command;

typedef struct {
    bcn_i32 accumulator;
    bcn_u32 executed;
} cmd_state;

/* A handler: takes the machine state and the argument, returns a status. */
typedef bcn_status (*cmd_handler)(cmd_state *st, bcn_i32 arg);

void       cmd_reset(cmd_state *st);
bcn_status cmd_execute(cmd_state *st, const command *cmd);
bcn_u32    cmd_run_program(cmd_state *st, const command *program, bcn_u16 n);
bcn_i32    cmd_accumulator(const cmd_state *st);
bcn_u32    cmd_total_executed(void);

#endif /* BEACON_COMMAND_H */
