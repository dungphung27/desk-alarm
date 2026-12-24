#include "encoder.hpp"
#include "app_config.hpp"
#include <stdint.h>

static int previous = 0;
static int accumulator = 0;

// Bang chuyen trang thai quadrature, giong V6.3.
static const int8_t transitions[16] = {
     0,  1, -1,  0,
    -1,  0,  0,  1,
     1,  0,  0, -1,
     0, -1,  1,  0
};

void encoder_reset(int ab)
{
    previous = ab;
    accumulator = 0;
}

int encoder_decode_step(int ab)
{
    if ((previous ^ ab) == 3) {
        // Hai bit cung thay doi: mat canh hoac tin hieu khong hop le.
        accumulator = 0;
    } else {
        int index = (previous << 2) | ab;
        accumulator += transitions[index] * ENCODER_DIR;
    }

    previous = ab;

    if (accumulator >= ENCODER_STEPS) {
        accumulator = 0;
        return 1;
    }
    if (accumulator <= -ENCODER_STEPS) {
        accumulator = 0;
        return -1;
    }

    return 0;
}
