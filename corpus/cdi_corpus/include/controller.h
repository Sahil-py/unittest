/* controller.h - the integration layer that ties the modules together.
 *
 * Exercises: deep DIRECT-CALL chains across translation units (controller -> sensor -> fixed_point,
 * controller -> command, controller -> state_machine), INDIRECT application through a
 * function-pointer typedef, a dense multi-branch classifier (switch + if chains) for CFG/decision
 * coverage, and a mix of every value shape as parameters and globals.
 */
#ifndef BEACON_CONTROLLER_H
#define BEACON_CONTROLLER_H

#include "beacon_types.h"
#include "sensor.h"
#include "command.h"
#include "state_machine.h"

typedef struct {
    sensor     input;
    cmd_state  cmd;
    sm_context sm;
    bcn_mode   mode;
    bcn_i32    setpoint;
} controller;

void       controller_init(controller *c, bcn_u8 channel);
bcn_status controller_configure(controller *c, bcn_mode mode, bcn_i32 setpoint);
bcn_i32    controller_step(controller *c);
bcn_mode   controller_classify(bcn_i32 error, bcn_u8 faulted);
bcn_i32    controller_apply_transform(bcn_i32 value, bcn_transform fn);
bcn_i32    controller_pipeline(controller *c, const command *program, bcn_u16 n);
bcn_bool   controller_healthy(const controller *c);

#endif /* BEACON_CONTROLLER_H */
