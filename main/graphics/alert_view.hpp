#pragma once
#include "app_state.hpp"
#include <cstdint>
// Draw a full-screen alert into the existing graphics framebuffer.
void render_alert(const state_t &state, uint32_t frame);
