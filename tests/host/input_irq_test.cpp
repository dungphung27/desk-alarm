#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <deque>
#include <vector>
#include "input_gpio.hpp"
#include "app_events.hpp"
#include "tasks.hpp"
#include "esp_timer.h"

struct MockQueue {
    size_t capacity = 0;
    size_t item_size = 0;
    std::deque<std::vector<unsigned char>> items;
};

struct HardwareEdge {
    int64_t at;
    gpio_num_t pin;
    int level;
};

struct Handler {
    gpio_isr_t callback = nullptr;
    void *arg = nullptr;
    bool enabled = false;
    int type = GPIO_INTR_DISABLE;
};

struct EndTest {};

static MockQueue input_mock;
static Handler handlers[32];
static int levels[32];
static int64_t clock_us;
static std::vector<HardwareEdge> schedule;
static size_t edge_index;
static std::vector<event_t> app_events;
static std::vector<TickType_t> waits;
static int gpio_reads;
static int service_installs;
static int queue_resets;
static int64_t batch_until;

int64_t esp_timer_get_time() { return clock_us; }

esp_err_t gpio_config(const gpio_config_t *) { return ESP_OK; }
esp_err_t gpio_install_isr_service(int)
{
    service_installs++;
    return ESP_OK;
}
esp_err_t gpio_isr_handler_add(gpio_num_t pin, gpio_isr_t fn, void *arg)
{
    handlers[pin].callback = fn;
    handlers[pin].arg = arg;
    handlers[pin].enabled = true;
    return ESP_OK;
}
esp_err_t gpio_set_intr_type(gpio_num_t pin, int type)
{
    handlers[pin].type = type;
    return ESP_OK;
}
esp_err_t gpio_intr_enable(gpio_num_t pin)
{
    handlers[pin].enabled = true;
    return ESP_OK;
}
esp_err_t gpio_intr_disable(gpio_num_t pin)
{
    handlers[pin].enabled = false;
    return ESP_OK;
}
int gpio_get_level(gpio_num_t pin)
{
    gpio_reads++;
    return levels[pin];
}

QueueHandle_t xQueueCreate(UBaseType_t length, size_t size)
{
    input_mock = {};
    input_mock.capacity = length;
    input_mock.item_size = size;
    return &input_mock;
}

BaseType_t xQueueSendFromISR(QueueHandle_t q, const void *data, BaseType_t *wake)
{
    if (q->items.size() == q->capacity) {
        return pdFALSE;
    }
    const unsigned char *bytes = static_cast<const unsigned char *>(data);
    q->items.emplace_back(bytes, bytes + q->item_size);
    *wake = pdTRUE;
    return pdTRUE;
}

BaseType_t xQueueReset(QueueHandle_t q)
{
    q->items.clear();
    queue_resets++;
    return pdTRUE;
}

static void inject_edge()
{
    const HardwareEdge edge = schedule[edge_index++];
    clock_us = std::max(clock_us, edge.at);

    if (levels[edge.pin] == edge.level) {
        return;
    }
    levels[edge.pin] = edge.level;

    Handler &handler = handlers[edge.pin];
    if (handler.enabled && handler.type == GPIO_INTR_ANYEDGE) {
        assert(handler.callback);
        handler.callback(handler.arg);
    }
}

// Simulate FreeRTOS blocking, waking on an IRQ, or timing out on a tick.
BaseType_t xQueueReceive(QueueHandle_t q, void *data, TickType_t wait)
{
    waits.push_back(wait);

    if (batch_until > 0) {
        // CPU is unavailable for an interval: hardware ISR queues a burst.
        while (edge_index < schedule.size() && schedule[edge_index].at <= batch_until) {
            inject_edge();
        }
        clock_us = std::max(clock_us, batch_until);
        batch_until = 0;
    }

    if (q->items.empty() && wait != 0) {
        int64_t limit = INT64_MAX;
        if (wait != portMAX_DELAY) {
            // Tick-based timeout: it can arrive slightly before the us deadline.
            limit = (clock_us / 10000 + wait) * 10000;
        }

        while (q->items.empty() && edge_index < schedule.size() &&
               schedule[edge_index].at <= limit) {
            inject_edge();
        }

        if (q->items.empty()) {
            if (wait == portMAX_DELAY) {
                throw EndTest{};
            }
            clock_us = std::max(clock_us, limit);
        }
    }
    if (q->items.empty()) {
        return pdFALSE;
    }

    std::memcpy(data, q->items.front().data(), q->item_size);
    q->items.pop_front();
    return pdTRUE;
}

void app_event_send(event_t event)
{
    app_events.push_back(event);
}

static void setup()
{
    std::fill(std::begin(levels), std::end(levels), 1);
    for (auto &handler : handlers) handler = {};
    clock_us = 1000000;
    edge_index = 0;
    schedule.clear();
    app_events.clear();
    waits.clear();
    gpio_reads = 0;
    service_installs = 0;
    queue_resets = 0;
    batch_until = 0;
    assert(input_gpio_init());
    assert(service_installs == 1);
    assert(input_mock.capacity == 128);
    // Input interrupts remain disabled until InputTask samples the initial state.
    assert(!handlers[ENC_A].enabled && !handlers[ENC_SW].enabled);
}

static void edge(int64_t offset, gpio_num_t pin, int level)
{
    schedule.push_back({1000000 + offset, pin, level});
}

static void run()
{
    std::stable_sort(schedule.begin(), schedule.end(),
                     [](const HardwareEdge &a, const HardwareEdge &b) {
                         return a.at < b.at;
                     });
    try {
        input_task(nullptr);
        assert(false);
    } catch (const EndTest &) {}
    assert(waits.back() == portMAX_DELAY);
    assert(edge_index == schedule.size());
}

static void expect(std::initializer_list<event_t> expected)
{
    assert(app_events == std::vector<event_t>(expected));
}

int main()
{
    // No periodic GPIO polls or timer wake-ups when idle.
    setup();
    run();
    expect({});
    assert(waits.size() == 1 && waits[0] == portMAX_DELAY);
    assert(gpio_reads == 2
#if ENABLE_EXTERNAL_BUTTON
        + 3
#else
        + 2
#endif
    );
    puts("PASS: idle blocks indefinitely, no polling, inputs enabled by ISR");

    // Complete encoder detents in both directions.
    setup();
    edge(1000, ENC_B, 0);
    edge(2000, ENC_A, 0);
    edge(3000, ENC_B, 1);
    edge(4000, ENC_A, 1);
    edge(5000, ENC_A, 0);
    edge(6000, ENC_B, 0);
    edge(7000, ENC_A, 1);
    edge(8000, ENC_B, 1);
    run();
    expect({EV_CW, EV_CCW});
    puts("PASS: both encoder directions, queued from real ISR driver");

    // Button noise and bounce, followed by a short press on encoder.
    setup();
    edge(10000, ENC_SW, 0);
    edge(14000, ENC_SW, 1);
    edge(18000, ENC_SW, 0);
    edge(100000, ENC_SW, 1);
    edge(103000, ENC_SW, 0);
    edge(106000, ENC_SW, 1);
    run();
    expect({EV_CLICK, EV_PRESS});
    // No continuous polling of the button while confirming debounce.
    assert(gpio_reads < 20);
    puts("PASS: debounce via deadline, one click and one short press");

    // Long press: EV_HOLD only once, no EV_PRESS on release.
    setup();
    edge(12345, ENC_SW, 0);
    edge(1400000, ENC_SW, 1);
    run();
    expect({EV_CLICK, EV_HOLD});
    puts("PASS: 800 ms hold, no repeated events, release suppresses short press");

    // BOOT and external buttons both produce EV_BOOT, one per down.
    setup();
    edge(10000, BOOT_SW, 0);
    edge(12000, BOOT_SW, 1);
    edge(13000, BOOT_SW, 0);
    edge(150000, BOOT_SW, 1);
#if ENABLE_EXTERNAL_BUTTON
    edge(200000, SNOOZE_SW, 0);
    edge(202000, SNOOZE_SW, 1);
    edge(205000, SNOOZE_SW, 0);
    edge(1800000, SNOOZE_SW, 1);
    run();
    expect({EV_BOOT, EV_BOOT});
#else
    run();
    expect({EV_BOOT});
#endif
    puts("PASS: BOOT/external button interrupts, no repeat on hold");

    // Ignore a switch already held at power on. Arm only after stable release.
    setup();
    levels[ENC_SW] = 0;
    edge(1000000, ENC_SW, 1);
    edge(1200000, ENC_SW, 0);
    edge(1300000, ENC_SW, 1);
    run();
    expect({EV_CLICK, EV_PRESS});
    puts("PASS: boot-held button ignored until release");

    // Overlapping button and encoder activity, no loss of other input types.
    setup();
    edge(10000, ENC_SW, 0);
    edge(20000, ENC_B, 0);
    edge(30000, ENC_A, 0);
    edge(40000, ENC_B, 1);
    edge(50000, ENC_A, 1);
    edge(60000, BOOT_SW, 0);
    edge(90000, ENC_SW, 1);
    edge(150000, BOOT_SW, 1);
    run();
    expect({EV_CLICK, EV_CW, EV_BOOT, EV_PRESS});
    puts("PASS: simultaneous input paths and deadline ordering");

    // Delayed scheduling: timestamps preserve short/long classification even
    // if press and release both accumulated in the FIFO before it was drained.
    setup();
    edge(10000, ENC_SW, 0);
    edge(90000, ENC_SW, 1);
    batch_until = 2200000;
    run();
    expect({EV_CLICK, EV_PRESS});
    setup();
    edge(10000, ENC_SW, 0);
    edge(1000000, ENC_SW, 1);
    batch_until = 2200000;
    run();
    expect({EV_CLICK, EV_HOLD});
    puts("PASS: ISR timestamps preserve short/long press under queue backlog");

    // Overflow: 140 transitions with no consumer, then a valid new press.
    setup();
    for (int i = 0; i < 140; ++i) {
        edge(1000 + i * 100, BOOT_SW, i % 2);
    }
    edge(200000, BOOT_SW, 0);
    edge(300000, BOOT_SW, 1);
    batch_until = 1100000;
    run();
    expect({EV_BOOT});
    assert(queue_resets == 1);
    assert(input_gpio_dropped() > 0);
    puts("PASS: queue overflow detected, resynchronizes without false gesture");
}
