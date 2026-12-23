#pragma once
#include <stdbool.h>
#include <stdint.h>
void gfx_clear(void);
const uint8_t *gfx_buffer(void);
void gfx_rect(int x, int y, int w, int h, bool on);
void gfx_border(int x, int y, int w, int h);
void gfx_text(int x, int y, const char *s, int z, bool on);
void gfx_center(int y, const char *s, int z);
