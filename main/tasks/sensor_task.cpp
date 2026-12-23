#include "tasks.hpp"
#if ENABLE_DHT22
#include "dht22.hpp"
#include "app_events.hpp"
#include "freertos/task.h"
#include "esp_log.h"

void sensor_task(void *arg)
{
    (void)arg;
    dht22_init();
    for (;;) {
        sensor_sample_t sample = dht22_read();
        if(sample.ok) ESP_LOGI("DHT22","T=%.1f C H=%.1f %%",sample.temp10/10.0,sample.hum10/10.0);
        else ESP_LOGW("DHT22","Read failed (timing/checksum); check pull-up");
        app_sensor_publish(&sample);
        vTaskDelay(pdMS_TO_TICKS(SENSOR_PERIOD_MS));
    }
}
#endif
