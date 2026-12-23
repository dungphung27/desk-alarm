#pragma once
#include <stdbool.h>
#include "freertos/FreeRTOS.h"

bool encoder_init(void);
// Wait for one edge, return +1/-1 for a full step or 0 otherwise.
int encoder_wait_step(TickType_t wait);
