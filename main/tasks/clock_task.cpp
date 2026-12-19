#include "tasks.hpp"
#include "app_events.hpp"
#include "freertos/task.h"
#include "esp_log.h"
#include "ds3231.hpp"
#if ENABLE_RTC
static TaskHandle_t rtc_task_handle{};
static void sqw_isr(void *) {
    BaseType_t w=pdFALSE;
    vTaskNotifyGiveFromISR(rtc_task_handle,&w);
    if(w)portYIELD_FROM_ISR();
}
#endif
void clock_task(void *arg) {
    (void)arg;
#if ENABLE_RTC
    // Encoder installed the shared GPIO ISR service before this task starts.
    rtc_task_handle=xTaskGetCurrentTaskHandle();
    gpio_config_t c{};c.pin_bit_mask=1ULL<<RTC_SQW;c.mode=GPIO_MODE_INPUT;
    c.pull_up_en=GPIO_PULLUP_ENABLE;c.pull_down_en=GPIO_PULLDOWN_DISABLE;c.intr_type=GPIO_INTR_DISABLE;
    bool irq=gpio_config(&c)==ESP_OK && gpio_set_intr_type(RTC_SQW,GPIO_INTR_NEGEDGE)==ESP_OK && gpio_isr_handler_add(RTC_SQW,sqw_isr,nullptr)==ESP_OK;
    bool configured=false;int previous=-2;int previous_irq=-1;
    for (;;) {
        rtc_set_t req{};
        if(app_rtc_take(&req)) {
            configured=rtc_set(req.seconds,req.date);
            ESP_LOGI("RTC","Web time write: %s",configured?"OK":"FAILED");
        }
        if(!configured)configured=rtc_configure();
        int sec=0,day=0;int valid=rtc_read(sec,day);
        if(valid<0)configured=false;
        if(valid!=previous){ESP_LOGI("RTC","%s",valid==1?"DS3231 valid":valid==0?"Set date/time from Web (OSF or invalid)":"I2C error");previous=valid;}
        app_rtc_publish(sec,day,valid);
        // Fallback polls RTC and keeps focus timer alive if SQW is missing.
        bool pulse=irq && ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(1250))>0;
        if(!irq)vTaskDelay(pdMS_TO_TICKS(1000));
        if(static_cast<int>(pulse)!=previous_irq){ESP_LOGI("RTC","%s",pulse?"SQW interrupt":"SQW timeout; polling");previous_irq=pulse;}
    }
#else
    TickType_t t=xTaskGetTickCount();for(;;){vTaskDelayUntil(&t,pdMS_TO_TICKS(CLOCK_PERIOD_MS));app_event_send(EV_TICK);}
#endif
}
