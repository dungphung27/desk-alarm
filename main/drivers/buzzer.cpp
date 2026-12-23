#include "buzzer.hpp"
#include "app_config.hpp"
#include "esp_err.h"
#include "driver/ledc.h"
void buzzer_init() {
    // With direct PCB wiring, default is high-impedance, not a current source.
    gpio_config_t c{};c.pin_bit_mask=1ULL<<BUZZER_PIN;c.mode=GPIO_MODE_INPUT;c.pull_up_en=GPIO_PULLUP_DISABLE;c.pull_down_en=GPIO_PULLDOWN_DISABLE;c.intr_type=GPIO_INTR_DISABLE;
    ESP_ERROR_CHECK(gpio_config(&c));
#if ENABLE_BUZZER
    ESP_ERROR_CHECK(gpio_set_level(BUZZER_PIN,0));
#if BUZZER_ACTIVE
    ESP_ERROR_CHECK(gpio_set_direction(BUZZER_PIN,GPIO_MODE_OUTPUT));
#else
    ledc_timer_config_t t{};t.speed_mode=LEDC_LOW_SPEED_MODE;t.duty_resolution=LEDC_TIMER_10_BIT;t.timer_num=LEDC_TIMER_0;t.freq_hz=2000;t.clk_cfg=LEDC_AUTO_CLK;
    ESP_ERROR_CHECK(ledc_timer_config(&t));
    ledc_channel_config_t ch{};ch.gpio_num=BUZZER_PIN;ch.speed_mode=LEDC_LOW_SPEED_MODE;ch.channel=LEDC_CHANNEL_0;ch.intr_type=LEDC_INTR_DISABLE;ch.timer_sel=LEDC_TIMER_0;ch.duty=0;ch.hpoint=0;
    ESP_ERROR_CHECK(ledc_channel_config(&ch));
#endif
#endif
}
void buzzer_tone(unsigned hz, int volume) {
#if ENABLE_BUZZER
    if (volume < 0) volume = 0;
    if (volume > 100) volume = 100;
    if (!volume) hz = 0;
#if BUZZER_ACTIVE
    gpio_set_level(BUZZER_PIN,hz!=0);
#else
    if(hz)ledc_set_freq(LEDC_LOW_SPEED_MODE,LEDC_TIMER_0,hz);
    ledc_set_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0,hz ? ((512U * volume + 50U) / 100U) : 0);
    ledc_update_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_0);
#endif
#else
    (void)hz; (void)volume;
#endif
}
