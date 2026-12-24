#pragma once

// Giai ma hai bit A/B. Khong doi GPIO, ISR hoac queue tai day.
void encoder_reset(int ab);
int encoder_decode_step(int ab);
