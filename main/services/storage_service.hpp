#pragma once
#include "app_state.hpp"
#ifndef ENABLE_PERSISTENCE
#define ENABLE_PERSISTENCE 1
#endif
bool storage_init();
void storage_restore(state_t &state);
void storage_offer(const state_t &state);
void storage_task(void *arg);
