#ifndef FINGER_INPUTS_H
#define FINGER_INPUTS_H

#include <stdint.h>

// Initializes the GPIO pins for finger inputs
void finger_gpio_init(void);

// Task to handle finger input processing
void finger_gpio_task(void *arg);

// Retrieves the current states of the fingers
void get_finger_states(uint8_t states[3]);

#endif
