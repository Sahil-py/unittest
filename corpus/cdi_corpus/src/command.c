#include "command.h"

/* File-scope RW global: total commands executed across all machines (carried state). */
static bcn_u32 g_total_executed = 0;

/* ---- handlers: the dispatch-table targets --------------------------------------------------- */

static bcn_status handle_nop(cmd_state *st, bcn_i32 arg)
{
    (void)st;
    (void)arg;
    return BCN_OK;
}

static bcn_status handle_set(cmd_state *st, bcn_i32 arg)
{
    if (st == 0) {
        return BCN_ERR_NULL;
    }
    st->accumulator = arg;
    return BCN_OK;
}

static bcn_status handle_add(cmd_state *st, bcn_i32 arg)
{
    if (st == 0) {
        return BCN_ERR_NULL;
    }
    /* Overflow guard: a boundary decision before committing the add. */
    int64_t r = (int64_t)st->accumulator + (int64_t)arg;
    if (r > (int64_t)0x7FFFFFFF || r < (int64_t)(-0x7FFFFFFF - 1)) {
        return BCN_ERR_RANGE;
    }
    st->accumulator = (bcn_i32)r;
    return BCN_OK;
}

static bcn_status handle_clear(cmd_state *st, bcn_i32 arg)
{
    (void)arg;
    if (st == 0) {
        return BCN_ERR_NULL;
    }
    st->accumulator = 0;
    return BCN_OK;
}

/* ---- the dispatch table: an ARRAY of function pointers, INDEXED by opcode -------------------- */
static const cmd_handler k_handlers[CMD_COUNT] = {
    handle_nop,     /* CMD_NOP   */
    handle_set,     /* CMD_SET   */
    handle_add,     /* CMD_ADD   */
    handle_clear,   /* CMD_CLEAR */
};

/* Reset the machine. */
void cmd_reset(cmd_state *st)
{
    if (st == 0) {
        return;
    }
    st->accumulator = 0;
    st->executed = 0;
}

/* Execute one command: bounds-check the opcode, dispatch through the table (INDIRECT call), and
 * update both the per-machine and the global execution counters. */
bcn_status cmd_execute(cmd_state *st, const command *cmd)
{
    if (st == 0 || cmd == 0) {
        return BCN_ERR_NULL;
    }
    if ((bcn_u32)cmd->op >= (bcn_u32)CMD_COUNT) {
        return BCN_ERR_RANGE;              /* opcode out of table range */
    }
    cmd_handler fn = k_handlers[cmd->op];
    if (fn == 0) {
        return BCN_ERR_STATE;              /* table hole - defensive */
    }
    bcn_status rc = fn(st, cmd->arg);      /* indirect call */
    if (rc == BCN_OK) {
        st->executed = st->executed + 1u;
        g_total_executed = g_total_executed + 1u;
    }
    return rc;
}

/* Run a program of commands, returning how many succeeded. Loop + direct call to cmd_execute. */
bcn_u32 cmd_run_program(cmd_state *st, const command *program, bcn_u16 n)
{
    bcn_u32 ok = 0;
    if (st == 0 || program == 0) {
        return 0;
    }
    for (bcn_u16 i = 0; i < n; ++i) {
        if (cmd_execute(st, &program[i]) == BCN_OK) {
            ok = ok + 1u;
        }
    }
    return ok;
}

/* Accessor. */
bcn_i32 cmd_accumulator(const cmd_state *st)
{
    if (st == 0) {
        return 0;
    }
    return st->accumulator;
}

/* Reads the global counter (carried state read). */
bcn_u32 cmd_total_executed(void)
{
    return g_total_executed;
}
