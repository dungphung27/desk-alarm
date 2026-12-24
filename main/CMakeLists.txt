idf_component_register(
    SRCS
        "main.cpp"
        "core/app_events.cpp"
        "core/app_fsm.cpp"
        "drivers/i2c_bus.cpp"
        "drivers/oled.cpp"
        "drivers/encoder.cpp"
        "drivers/input_gpio.cpp"
        "drivers/dht22.cpp"
        "drivers/ds3231.cpp"
        "drivers/buzzer.cpp"
        "graphics/graphics.cpp"
        "graphics/alert_view.cpp"
        "tasks/input_task.cpp"
        "tasks/clock_task.cpp"
        "tasks/display_task.cpp"
        "tasks/sensor_task.cpp"
        "tasks/alarm_task.cpp"
        "services/storage_service.cpp"
        "services/wifi_service.cpp"
        "services/web_server.cpp"
        "services/ota_service.cpp"
    INCLUDE_DIRS "." "core" "drivers" "graphics" "tasks" "services"
    REQUIRES app_update esp_app_format bootloader_support esp_partition esp_driver_gpio esp_driver_i2c esp_driver_ledc esp_timer esp_wifi esp_event esp_netif nvs_flash esp_http_server json esp_hw_support
    EMBED_TXTFILES "web/index.html" "web/style.css" "web/app.js"
)

# ESP-IDF C APIs remain usable from C++.
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
