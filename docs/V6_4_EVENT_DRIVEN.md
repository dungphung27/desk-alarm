# Desk Alarm V6.4 — Event-driven input & clean code

Bản cập nhật trên firmware V6.3 của nhóm Curry. Giữ ESP32-C3, OLED SSD1309, DS3231, DHT22, encoder, buzzer PWM, 8 báo thức, Focus, NVS, Wi-Fi/WebSocket, OTA và bảng phân vùng 4 MB. Không đổi thứ tự chân GPIO, định dạng các bản ghi NVS, REST API hay project name `oled_test`.

## 1. Luồng sự kiện mới

```mermaid
flowchart TD
    E["Encoder CLK/DT: GPIO3/0"] --> ISR["input_isr (ANYEDGE)"]
    B["Encoder SW/BOOT/PBS-110: GPIO1/9/18"] --> ISR
    ISR -->|"xQueueSendFromISR, GPIO + level + timestamp"| IQ["Input Queue: 128"]
    IQ --> IT["InputTask, priority 6"]
    D["Timeout mot lan: debounce 25 ms / hold 800 ms"] --> IT
    IT -->|"EV_CW / EV_CCW / EV_CLICK / EV_PRESS / EV_HOLD / EV_BOOT"| EQ["Event Queue: 48"]
    RTC["RTC SQW: GPIO6"] --> RT["RTCTask, priority 4"]
    RT --> EQ
    EQ --> APP["AppTask, priority 5: FSM"]
    APP --> OLED["DisplayTask, priority 3"]
    APP --> AUDIO["AlarmTask, priority 4"]
    APP --> NVS["StorageTask, priority 2"]
```

- Cả 5 đường tín hiệu đầu vào đều dùng ngắt hai cạnh. ISR không delay, không chống dội, không xử lý menu.
- `InputTask` giải mã encoder và lưu trạng thái từng nút. Nút bị giữ lúc khởi động được bỏ qua cho đến khi nhả ổn định.
- Chống dội dùng deadline 25 ms kể từ cạnh gần nhất; giữ encoder dùng deadline 800 ms kể từ lần nhấn ổn định. Không dùng polling 10 ms hoặc timer định kỳ. Task tính thời gian chờ tới deadline gần nhất, đưa vào `xQueueReceive()`. Khi không còn deadline, chờ `portMAX_DELAY`. Deadline lấy từ `esp_timer_get_time()` và timestamp của ISR; tick FreeRTOS vẫn là 100 Hz, nên thời điểm phát sự kiện có độ trễ lập lịch.
- Nút encoder phát `EV_CLICK` lúc xác nhận nhấn, `EV_PRESS` lúc nhả nếu chưa giữ, `EV_HOLD` một lần nếu giữ đủ lâu. PBS-110 và BOOT phát `EV_BOOT` lúc xác nhận nhấn. Các gesture và ý nghĩa ở FSM giữ nguyên.
- Nếu FIFO đầy, bộ đếm bị mất cạnh tăng. InputTask tắt riêng ngắt các nút/encoder, xóa dữ liệu không còn đầy đủ, lấy mức GPIO hiện tại và bật lại ngắt; bỏ qua thao tác đang dở để tránh phát nhấn/giữ giả. Không thay đổi ngắt RTC. Tình huống quá tải có thể làm mất một số thao tác vật lý, không cam kết queue không bao giờ đầy.
- Cấu trúc vẫn dùng vòng đời FreeRTOS task `for (;;)`, nhưng task ở trạng thái Blocked khi không có sự kiện. Vòng lặp này không phải busy polling.

## 2. Sơ đồ task và queue

8 task ứng dụng chính không đổi:

| Task | Priority | Stack (byte) |
|---|---:|---:|
| InputTask | 6 | 3072 |
| AppTask | 5 | 4096 |
| RTCTask | 4 | 4096 |
| AlarmTask | 4 | 3072 |
| SensorTask | 4 | 3072 |
| DisplayTask | 3 | 4096 |
| NetworkTask | 3 | 6144 |
| StorageTask | 2 | 3072 |

HTTP Server chạy task riêng (P3, 8192 byte), OTAReboot tạm thời (P3, 2048 byte). Ngoài ra có task hệ thống ESP-IDF.

10 queue do ứng dụng tạo vẫn giữ sức chứa:

| Queue | Phần tử | Dữ liệu |
|---|---:|---|
| input_queue | 128 | input_edge_t: pin, level, time_us (thay edges cũ) |
| events | 48 | app_message_t |
| display | 1 | state_t |
| snapshot | 1 | state_t |
| alarm | 1 | audio_state_t |
| sensor_queue | 1 | sensor_sample_t |
| rtc_requests | 1 | rtc_set_t |
| Storage queue | 1 | record_t |
| Network requests | 4 | Request |
| Network snapshots | 1 | network_state_t |

Input Queue dùng bản ghi có timestamp thay vì 1 byte A/B, vì vậy tăng RAM dành cho queue. Các kích thước stack cũ được giữ; cần đo thực tế heap và stack high-water mark trên ESP32-C3.

RTCTask tiếp tục chờ Task Notification từ SQW, timeout 1250 ms khi mất xung. SensorTask vẫn đọc DHT22 định kỳ theo đúng yêu cầu cảm biến; NetworkTask, StorageTask và DisplayTask giữ các timeout phục vụ WebSocket, NVS và hiệu ứng. Không thay đổi driver DHT22 hoặc giao thức mạng.

## 3. File chính để học và trình bày

| File | Vai trò |
|---|---|
| main/drivers/input_gpio.cpp | Khởi tạo GPIO/ISR, tạo Input Queue, nạp queue bằng xQueueSendFromISR, xả bằng xQueueReceive |
| main/drivers/encoder.cpp | Giải mã A/B qua bảng trạng thái, không còn sở hữu queue hoặc ISR |
| main/tasks/input_task.cpp | Chờ IRQ/deadline, chống dội, nhận diện gesture, phát sự kiện |
| main/core/app_events.cpp | Khởi tạo và truyền dữ liệu qua Event Queue, mailbox |
| main/core/app_fsm.cpp | AppTask; các hàm update_clock, update_focus, handle_web_command, handle_local_event, publish_state và hàm cho từng tab |
| main/tasks/alarm_task.cpp | Chờ audio mailbox hoặc deadline; các hàm phát âm, chuyển bước, xử lý ưu tiên; không dùng lambda |
| main/tasks/clock_task.cpp | Cấu hình SQW, Task Notification, đọc/ghi RTC |
| main/main.cpp | Tạo 8 task với priority và stack cũ |

Các module Web, Wi-Fi, NVS, OTA, đồ họa và driver phần cứng khác không được viết lại logic; tránh tạo rủi ro hồi quy.

## 4. Kiểm tra trên máy tính

Từ thư mục project:

```bash
bash tests/host/run.sh
```

Kiểm tra hồi quy V6.3 (FSM, 8 báo thức, giờ/ngày, Focus, âm thanh, giao diện framebuffer, NVS, OTA mock), cộng test InputTask + GPIO ISR mock:
- Không polling khi rảnh.
- Encoder hai chiều.
- Chống dội, nhấn ngắn và nhấn giữ.
- BOOT/nút ngoài, nút bị giữ khi khởi động.
- Thao tác đồng thời.
- Thứ tự sự kiện khi dữ liệu bị dồn trong queue.
- Phục hồi khi Input Queue đầy.

So sánh thuật toán trước/sau, cần bản sao mã nguồn gốc V6.3:

```bash
bash tests/host/compare_v63.sh /duong/dan/smart_clock_v6_3_goc
```

Trong lần kiểm tra này, 20.020 sự kiện mô phỏng đã cho cùng chuỗi state, audio và yêu cầu RTC giữa hai phiên bản. Các test host đã pass. Chưa build bằng toolchain ESP-IDF và chưa xác nhận trên ESP32-C3 thực; không coi đây là bài đo hiệu năng phần cứng.

## 5. Build và nạp OTA

Với bản cập nhật patch ZIP, giải nén tại thư mục project V6.3 (chứa main/ và CMakeLists.txt). Patch không chứa README.md, sdkconfig, partitions.csv hoặc ảnh, nên giữ tài liệu và cấu hình nhóm đã có.

```bash
# Kiểm tra mã nguồn hiện tại trước khi ghi đè.
git status
# Giải nén patch vào thư mục gốc project.
unzip -o ~/Downloads/smart_clock_v6_4_update.zip
bash tests/host/run.sh
idf.py build
```

Điều kiện: thiết bị đã chạy firmware OTA V6.2/V6.3, ESP-IDF và bảng phân vùng tương thích. Tệp nạp là `build/oled_test.bin` (project version 6.4.0). Không thay đổi partition table và không erase flash.

- Tạm dừng Focus, xác nhận chuông đang reo.
- Trên OLED của firmware hiện tại: SET → OTA UPDATE; nhấn encoder để lấy mã.
- Trên Web → Firmware: tải file bin, nhập mã và cập nhật. Không ngắt nguồn.
- Sau khởi động kiểm tra version 6.4.0, các nút, encoder hai chiều, báo thức, Focus, RTC, NVS, Web.
- Giữ USB để phục hồi trong trường hợp build/nạp hoặc ISR phần cứng có lỗi. GPIO18 vẫn dùng nút PBS-110; không dùng USB native đồng thời trên chân đó.

Patch không ghi đè README nhóm. Khi cập nhật tài liệu, sửa mục InputTask cũ từ "quét nút" thành "encoder và nút nhấn dùng GPIO ISR; chờ Input Queue/deadline chống dội và nhấn giữ"; cập nhật version 6.4.0 và đường dẫn file input_gpio.cpp. Giữ nguyên thông tin nhóm và đường dẫn ảnh.
