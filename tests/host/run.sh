#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
root=../..
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
g++ -std=c++17 -Wall -Wextra -I stubs -I "$root/main" -I "$root/main/core" -I "$root/main/drivers" -I "$root/main/services" -I "$root/main/tasks" -I "$root/main/graphics" test.cpp "$root/main/core/app_fsm.cpp" "$root/main/tasks/alarm_task.cpp" "$root/main/graphics/graphics.cpp" "$root/main/graphics/alert_view.cpp" -o "$out/test"
"$out/test"
g++ -std=c++17 -Wall -Wextra -I ota_stubs -I stubs -I "$root/main" -I "$root/main/core" -I "$root/main/services" ota_transport_test.cpp "$root/main/services/ota_service.cpp" -o "$out/ota_test"
"$out/ota_test"

# Exercise the actual GPIO ISR driver + InputTask with mocked FreeRTOS/GPIO.
g++ -std=c++17 -Wall -Wextra -I input_stubs -I stubs -I "$root/main" -I "$root/main/core" -I "$root/main/drivers" -I "$root/main/tasks" input_irq_test.cpp "$root/main/drivers/input_gpio.cpp" "$root/main/drivers/encoder.cpp" "$root/main/tasks/input_task.cpp" -o "$out/input_irq_test"
"$out/input_irq_test"
