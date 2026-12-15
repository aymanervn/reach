#ifndef REACH_TOOLS_REACH_SERVICE_TOUCHPAD_H
#define REACH_TOOLS_REACH_SERVICE_TOUCHPAD_H

#include <stdint.h>

void reach_helper_touchpad_start(void);
void reach_helper_touchpad_stop(void);
int32_t reach_helper_touchpad_switching(void);
void reach_helper_touchpad_cancel_switch(void);

#endif
