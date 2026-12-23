# Desk Alarm – Đồng hồ để bàn thông minh tích hợp IoT

**Thiết kế và triển khai đồng hồ để bàn thông minh tích hợp IoT sử dụng ESP32-C3 và FreeRTOS**

Đồ án cuối kỳ học phần **Kỹ thuật vi xử lý** · Khoa Điện tử và Trí tuệ nhân tạo, Trường Đại học Bách khoa – Đại học Đà Nẵng
Nhóm **Curry** · GVHD: **ThS. Hồ Viết Việt**

**Phiên bản firmware: V6.3.0**

![ESP-IDF](https://img.shields.io/badge/ESP--IDF-v5.3.1-E7352C) ![Target](https://img.shields.io/badge/target-ESP32--C3-blue) ![C++](https://img.shields.io/badge/C%2B%2B-17-00599C) ![FreeRTOS](https://img.shields.io/badge/RTOS-FreeRTOS-2E7D32)

<p align="center">
  <img src="docs/images/angle.jpg" height="300" alt="Mặt trước sản phẩm">
  &nbsp;
  <img src="docs/images/back.jpg" height="300" alt="Mặt sau sản phẩm">
</p>
<p align="center"><i>Sản phẩm thực tế: mặt trước có màn hình, encoder, nút nhấn; mặt sau có cảm biến DHT22, jack DC 5 V và công tắc.</i></p>

---

## Mục lục

1. [Giới thiệu](#1-giới-thiệu)
2. [Tính năng](#2-tính-năng)
3. [Phần cứng](#3-phần-cứng)
4. [Kiến trúc firmware](#4-kiến-trúc-firmware)
5. [Các chế độ và thao tác](#5-các-chế-độ-và-thao-tác)
6. [Giao diện web và API](#6-giao-diện-web-và-api)
7. [Lưu trạng thái khi mất nguồn](#7-lưu-trạng-thái-khi-mất-nguồn)
8. [Build và nạp firmware](#8-build-và-nạp-firmware)
9. [Cấu hình](#9-cấu-hình)
10. [Cấu trúc thư mục](#10-cấu-trúc-thư-mục)
11. [Nhóm thực hiện](#11-nhóm-thực-hiện)
12. [Tài liệu tham khảo](#12-tài-liệu-tham-khảo)

---

## 1. Giới thiệu

Một chiếc đồng hồ để bàn dùng khi học cần nhiều hơn việc hiển thị giờ: phải giữ đúng giờ khi mất điện, báo thức, hẹn giờ phiên học, cho biết nhiệt độ – độ ẩm và điều khiển được từ điện thoại mà **không cần Internet**.

Thách thức về hệ thống nhúng là ESP32-C3 chỉ có **một lõi xử lý**, nhưng phải phục vụ cùng lúc màn hình I²C, RTC, cảm biến DHT22 có yêu cầu thời gian chặt, encoder dùng ngắt và Wi-Fi/web server mà giao diện không bị khựng. Firmware giải quyết bằng **kiến trúc hướng sự kiện trên FreeRTOS**: 8 tác vụ ứng dụng chính trao đổi qua hàng đợi, trong đó chỉ một tác vụ trung tâm được phép thay đổi trạng thái hệ thống.

| Vấn đề | Giải pháp |
|---|---|
| Mất điện thì đồng hồ mất giờ | RTC DS3231 có pin dự phòng |
| Một lõi phải làm nhiều việc cùng lúc | Chia firmware thành 8 tác vụ FreeRTOS, trao đổi qua hàng đợi |
| Điều khiển từ điện thoại khi không có Internet | ESP32-C3 tự phát Wi-Fi và chạy web server nhúng |
| Mất điện thì mất cài đặt và phiên học | Lưu vào NVS; có điện lại thì phiên học ở trạng thái tạm dừng |
| Nâng cấp thiết bị phải tháo vỏ hoặc cắm USB | Cập nhật firmware qua Wi-Fi (OTA), ghi vào phân vùng ứng dụng dự phòng |

## 2. Tính năng

- **6 chế độ hiển thị** trên OLED 2,42 inch: `CLOCK`, `ALARM`, `FOCUS`, `ENV`, `WIFI`, `SETTINGS`. Trang CLOCK hiển thị giờ, ngày/tháng/năm và báo thức gần nhất; chỉ hiện tiến độ Focus khi phiên học đang chạy.
- **Báo thức**: tối đa 8 báo thức (A1–A8) lặp lại hằng ngày; đặt giờ, phút, bật/tắt độc lập bằng encoder hoặc web, xóa trên web và hoãn chuông 5 phút.
- **Hẹn giờ học FOCUS**: 1–120 phút (mặc định 25), có thanh tiến trình, bắt đầu / tạm dừng / đặt lại, cảnh báo riêng khi hết giờ.
- **Nhiệt độ, độ ẩm** từ DHT22, cập nhật mỗi 5 giây.
- **Giữ giờ** bằng pin của DS3231; đồng bộ giờ từ trình duyệt chỉ với một nút bấm.
- **Dashboard web nhúng** trong firmware: điều khiển và theo dõi hai chiều, trạng thái đẩy qua WebSocket khoảng 1 giây/lần.
- **Wi-Fi AP + STA**: luôn phát điểm truy cập riêng, đồng thời có thể kết nối router trong nhà.
- **Lưu trạng thái** báo thức, phiên học và các thiết lập tương tác vào NVS, khôi phục sau khi tắt – bật nguồn.
- **Cập nhật firmware qua Wi-Fi (OTA)**: tải file ứng dụng `.bin` từ dashboard sau khi xác thực mã trên OLED; kiểm tra ảnh firmware, khởi động từ phân vùng mới và hỗ trợ rollback.
- **Phản hồi thao tác**: buzzer thụ động tạo âm bằng PWM, điều chỉnh riêng âm lượng hiệu ứng và cảnh báo, tần số chuông; hỗ trợ đảo chiều encoder mà không đổi dây.

<p align="center">
  <img src="docs/images/clock.jpg" width="19%" alt="CLOCK">
  <img src="docs/images/set_hour.jpg" width="19%" alt="Chỉnh báo thức">
  <img src="docs/images/focus_run.jpg" width="19%" alt="FOCUS">
  <img src="docs/images/env.jpg" width="19%" alt="ENV">
  <img src="docs/images/wifi.jpg" width="19%" alt="WIFI">
</p>
<p align="center"><i>Ảnh sản phẩm ở phiên bản trước: CLOCK (báo thức 18:06 ON) · chỉnh giờ báo thức · FOCUS đang chạy · ENV 28,3 °C / 74,5 % · WIFI (đã che mật khẩu)</i></p>

## 3. Phần cứng

### 3.1. Sơ đồ khối

![Sơ đồ khối hệ thống](docs/images/so_do_khoi.png)

### 3.2. Danh mục linh kiện

| STT | Linh kiện / Module | Giao tiếp / Chân | Chức năng |
|:-:|---|---|---|
| 01 | ESP32-C3 DevKit | Vi điều khiển, Wi-Fi 2,4 GHz | Xử lý trung tâm: FreeRTOS, máy trạng thái, web server, NVS |
| 02 | OLED 2,42" SSD1309 128×64 | I²C – SDA 4, SCL 5 | Hiển thị 6 tab và hiệu ứng cảnh báo |
| 03 | RTC DS3231 + pin dự phòng | I²C chung + SQW (GPIO 6) | Giữ giờ khi mất nguồn, phát xung 1 Hz |
| 04 | Cảm biến DHT22 | Một dây – GPIO 7 | Đo nhiệt độ, độ ẩm |
| 05 | Encoder xoay KY-040 | CLK 3, DT 0, SW 1 | Xoay chỉnh giá trị/chọn mục, nhấn chọn, giữ ≥ 0,8 s tùy ngữ cảnh |
| 06 | Nút nhấn PBS-110 | GPIO 18 (kéo lên nội) | Chuyển tab, hoãn chuông, thoát khi đang chỉnh |
| 07 | Buzzer thụ động | GPIO 10 (LEDC PWM) | Chuông báo thức, âm báo hết giờ FOCUS và phản hồi thao tác |
| 08 | PCB tự thiết kế 10,5 × 7,5 cm | Đầu cắm, dây bus | Gắn kit và nối các module |
| 09 | Jack DC 5 V + công tắc | Nguồn vào | Cấp nguồn, bật/tắt thiết bị |

### 3.3. Sơ đồ nối chân

![Sơ đồ nối chân](docs/images/so_do_noi_chan.png)

Pinout khai báo trong [`main/app_config.hpp`](main/app_config.hpp):

| Tín hiệu | GPIO | Cấu hình trong firmware |
|---|:-:|---|
| I²C SDA / SCL | 4 / 5 | Bus dùng chung: OLED dò 0x3C/0x3D (400 kHz), DS3231 0x68 (100 kHz) |
| RTC SQW | 6 | Xung 1 Hz, ngắt cạnh xuống đánh thức tác vụ thời gian thực |
| Encoder CLK / DT / SW | 3 / 0 / 1 | CLK, DT ngắt mọi cạnh, giải mã bằng bảng tra; SW phân biệt nhấn ngắn và giữ |
| DHT22 DATA | 7 | Đọc 40 bit, có giới hạn thời gian chờ từng bit, kiểm tra checksum |
| Nút PBS-110 / BOOT | 18 / 9 | Kéo lên nội, chống dội 25 ms; hai nút sinh cùng một loại sự kiện |
| Buzzer | 10 | PWM 10 bit, điều chỉnh độ rộng xung và tần số, mẫu âm riêng cho báo thức, hết giờ FOCUS và thao tác |

> **Lưu ý phần cứng**
> - Sơ đồ chỉ vẽ đường tín hiệu; VCC/GND cấp theo từng module, GND nối chung. Toàn bộ tín hiệu ở mức logic 3,3 V.
> - GPIO18 cũng là chân USB D− của ESP32-C3; cần lưu ý nếu dùng USB native.
> - Buzzer đang được điều khiển trực tiếp từ GPIO10. Cần kiểm tra điện áp và dòng tiêu thụ của buzzer; nếu vượt khả năng của GPIO thì sử dụng mạch driver phù hợp với định mức linh kiện. Không cấp 5 V trực tiếp vào GPIO.
> - Trong bản vẽ PCB, khối màn hình dùng footprint OLED 0,96" có sẵn để định vị dây; sản phẩm thật gắn OLED 2,42" qua đầu cắm.

## 4. Kiến trúc firmware

### 4.1. Tác vụ và hàng đợi FreeRTOS

![Kiến trúc FreeRTOS](docs/images/kien_truc_freertos.png)

| Tác vụ | Ưu tiên | Stack (byte) | Vai trò |
|---|:-:|:-:|---|
| `InputTask` | 6 | 3072 | Nhận cạnh encoder từ hàng đợi ngắt, quét nút; gửi sự kiện xoay / nhấn / giữ |
| `AppTask` | 5 | 4096 | Chờ hàng đợi sự kiện (48 phần tử); cập nhật trạng thái, máy trạng thái, lập lịch 8 báo thức, FOCUS |
| `RTCTask` | 4 | 4096 | Được xung SQW đánh thức, đọc DS3231; ghi giờ khi web yêu cầu đồng bộ |
| `AlarmTask` | 4 | 3072 | Phát mẫu âm báo thức / hết giờ và phản hồi thao tác bằng LEDC PWM, ưu tiên cảnh báo |
| `SensorTask` | 4 | 3072 | Đọc DHT22 mỗi 5 giây |
| `DisplayTask` | 3 | 4096 | Vẽ OLED khi có bản sao trạng thái mới; 150 ms/khung khi có cảnh báo |
| `NetworkTask` | 3 | 6144 | Wi-Fi AP + STA, khởi tạo HTTP server, quét / kết nối router, đẩy WebSocket (HTTP server xử lý yêu cầu OTA) |
| `StorageTask` | 2 | 3072 | Gom thay đổi trong 750 ms rồi ghi NVS |

**Nguyên tắc thiết kế**

1. **Một nơi ghi trạng thái** – chỉ `AppTask` sửa `state_t`; các tác vụ khác chỉ gửi thông điệp hoặc đọc bản sao, nên không cần mutex cho việc chia sẻ `state_t`. Cổng xác thực OTA sử dụng mutex riêng để bảo vệ mã và trạng thái cập nhật.
2. **Hàm ngắt tối thiểu** – ngắt encoder chỉ đẩy trạng thái chân vào hàng đợi 128 phần tử, ngắt SQW chỉ đánh thức tác vụ; mọi xử lý nằm ngoài ngắt.
3. **Hàng đợi “bản mới nhất”** – hàng đợi đầu ra dài 1, ghi bằng `xQueueOverwrite`, nên `AppTask` không bao giờ bị chặn bởi bên nhận chậm.
4. **Thời gian đơn điệu** – FOCUS và hoãn chuông đếm theo `esp_timer`, chỉnh giờ RTC không làm sai bộ đếm.
5. **Dự phòng** – nếu 1,25 s không có xung SQW, `RTCTask` vẫn tự đọc DS3231.
6. **Lập lịch nhiều báo thức** – so khớp từng khung theo phút trong ngày, lưu dấu thời điểm đã báo để tránh phát lại trong cùng phút; các báo thức trùng giờ được xử lý cùng nhau. Hoãn chuông sử dụng bộ đếm đơn điệu riêng cho từng khung.
7. **Nâng cấp firmware** – HTTP server chuyển dữ liệu nhị phân vào phân vùng OTA không chạy; chỉ chọn phân vùng mới khi kiểm tra ảnh thành công. Sau khởi động, firmware kiểm tra các thành phần chính và xác nhận trạng thái chạy hoặc yêu cầu rollback.

### 4.2. Lưu đồ thuật toán

![Lưu đồ thuật toán](docs/images/luu_do_thuat_toan.png)

> Các sơ đồ minh họa kiến trúc ban đầu; V6.3 giữ nguyên các khối phần cứng và bổ sung bộ lập lịch báo thức, cấu hình âm thanh và dịch vụ OTA vào firmware.

## 5. Các chế độ và thao tác

| Chế độ | Nội dung |
|---|---|
| `CLOCK` | Giờ và ngày/tháng/năm từ DS3231, báo thức gần nhất; hiện thanh tiến trình khi FOCUS đang chạy; nhấn encoder để vào ALARM |
| `ALARM` | 8 khung A1–A8, mỗi báo thức lặp hằng ngày nếu bật; xoay chọn, nhấn bật/tắt, giữ để chỉnh giờ |
| `FOCUS` | Đếm ngược 1–120 phút, thanh tiến trình; trạng thái `READY` / `RUNNING` / `PAUSED` / `DONE` |
| `ENV` | Nhiệt độ, độ ẩm DHT22; báo `NO DATA` khi đọc lỗi |
| `WIFI` | Tên điểm phát, địa chỉ 192.168.4.1 hoặc IP nhận được từ router |
| `SETTINGS` | Âm lượng hiệu ứng/báo thức, tần số chuông, đảo chiều encoder, mở khóa OTA |

Ý nghĩa nút phụ thuộc ngữ cảnh, xét theo thứ tự ưu tiên **chuông reo → hết giờ FOCUS → đang chỉnh → bình thường**:

| Thao tác | Khi chuông reo | Khi hết giờ FOCUS | Đang chỉnh báo thức | Bình thường |
|---|---|---|---|---|
| Xoay encoder | – | – | Đổi giờ / phút / bật-tắt | ALARM: chọn khung · FOCUS (`READY`, `DONE`): ±1 phút · SET: chọn hoặc chỉnh giá trị |
| Nhấn encoder | Tắt chuông | Xác nhận | Sang bước tiếp; bước cuối thì lưu | CLOCK: vào ALARM · ALARM: bật/tắt hoặc thêm khung trống · FOCUS: bắt đầu/tạm dừng · SET: chọn/chỉnh |
| Giữ encoder ≥ 0,8 s | Tắt chuông | Xác nhận | Thoát, không lưu | ALARM: chỉnh giờ/phút/bật-tắt · FOCUS: đặt lại về `READY` · SET: thoát chỉnh |
| Nhấn PBS-110 / BOOT | Hoãn 5 phút | Xác nhận | Thoát, không lưu | Chuyển sang tab kế tiếp |

## 6. Giao diện web và API

### 6.1. Cách dùng

1. Kết nối điện thoại hoặc laptop vào Wi-Fi `SMART_CLOCK_xxxx` (WPA2, tối đa 3 thiết bị). Mật khẩu xem trên tab **WIFI** của OLED.
2. Mở `http://192.168.4.1`.
3. Muốn dùng trong mạng nhà: chọn mạng ở mục **Kết nối Wi-Fi**, nhập mật khẩu router. IP mới hiện trên tab WIFI; điểm phát riêng vẫn được giữ.
4. Lần đầu dùng, hoặc khi giờ/ngày chưa hợp lệ, nhấn **↻ Đồng bộ giờ từ trình duyệt** để ghi ngày giờ vào DS3231.
5. Mục **Báo thức** trên web cho phép thêm, chỉnh giờ, bật/tắt và xóa từng khung A1–A8. Tắt chuông không làm vô hiệu hóa báo thức của ngày hôm sau.
6. Mục **Cài đặt** cho phép chỉnh âm lượng, tần số chuông, đảo chiều encoder và thử âm thanh. Mục **Firmware** dùng để tải phiên bản ứng dụng mới qua OTA.

<p align="center"><img src="docs/images/dashboard.png" width="360" alt="Dashboard web"></p>
<p align="center"><i>Ảnh dashboard phiên bản trước; V6.3 bổ sung danh sách báo thức, cài đặt âm thanh và cập nhật firmware.</i></p>

### 6.2. Trình tự trao đổi gói tin

![Giao tiếp web](docs/images/giao_tiep_web.png)

Trang web (`main/web/index.html`, `style.css`, `app.js`) được nhúng vào firmware bằng `EMBED_TXTFILES`. Lệnh từ web **không** sửa trạng thái trực tiếp mà đi vào cùng hàng đợi sự kiện với nút bấm, nên OLED và web luôn hiển thị giống nhau.

### 6.3. Endpoint

| Phương thức | Đường dẫn | Chức năng |
|---|---|---|
| `GET` | `/`, `/style.css`, `/app.js` | Trả dashboard nhúng trong flash |
| `GET` | `/api/state` | JSON trạng thái (trình duyệt dùng khi WebSocket im lặng > 2,5 s) |
| `POST` | `/api/command` | Gửi lệnh JSON (tối đa 511 byte) |
| `GET` | `/api/wifi` | Trạng thái mạng |
| `POST` | `/api/wifi/scan` | Quét mạng Wi-Fi |
| `POST` | `/api/wifi/connect` | Kết nối router: `{"ssid": "...", "password": "..."}` (SSID 1–32 byte; mật khẩu rỗng hoặc 8–63 byte) |
| `WS` | `/ws` | Chỉ phát: đẩy JSON trạng thái khoảng 1 giây/lần |
| `POST` | `/api/ota` | Upload file ứng dụng nhị phân (`application/octet-stream`), yêu cầu header `X-OTA-Code` |

### 6.4. Lệnh `POST /api/command`

| `action` | Tham số | Ý nghĩa |
|---|---|---|
| `alarm_set` | `hour` 0–23, `minute` 0–59, `enabled` 0/1 | Đặt A1 (tương thích phiên bản cũ) |
| `alarm_slot_set` | `slot` 1–8, `hour` 0–23, `minute` 0–59, `enabled` 0/1 | Thêm hoặc chỉnh báo thức |
| `alarm_slot_toggle` | `slot` 1–8, `enabled` 0/1 | Bật/tắt một báo thức đã đặt |
| `alarm_slot_delete` | `slot` 1–8 | Xóa một báo thức |
| `alarm_stop` | – | Tắt các chuông đang reo và lượt hoãn còn chờ, không tắt lịch ngày sau |
| `alarm_snooze` | – | Hoãn 5 phút các chuông đang reo |
| `focus_set` | `minutes` 1–120 | Đặt thời lượng FOCUS (chỉ khi không chạy / tạm dừng) |
| `focus_start` | – | Bắt đầu hoặc tiếp tục |
| `focus_pause` | – | Tạm dừng |
| `focus_reset` | – | Đặt lại về `READY` |
| `focus_ack` | – | Xác nhận cảnh báo hết giờ |
| `clock_set` | `seconds` 0–86399, `date` YYYYMMDD (lịch hợp lệ 2000–2099) | Đồng bộ giờ, ngày vào DS3231 |
| `settings_set` | `ui_volume`, `alarm_volume` 0–100, `reversed` 0/1 | Chỉnh âm lượng và chiều encoder |
| `alarm_hz_set` | `hz` 1500–6000 | Tần số âm báo |
| `sound_test` | `alarm` 0/1 | Thử âm hiệu ứng hoặc báo thức |

Ví dụ:

```bash
curl -X POST http://192.168.4.1/api/command \
     -H "Content-Type: application/json" \
     -d '{"action":"alarm_slot_set","slot":2,"hour":18,"minute":6,"enabled":1}'
# → 202 {"queued":true}
```

| Mã | Ý nghĩa |
|:-:|---|
| `202` | Lệnh hợp lệ, đã đưa vào hàng đợi |
| `400` | Sai JSON, sai tên lệnh hoặc giá trị ngoài miền |
| `409` | Đang bận: đổi thời lượng khi FOCUS đang chạy / tạm dừng, hoặc mạng đang quét / kết nối |
| `503` | Hàng đợi sự kiện đầy, thử lại sau |

Endpoint OTA có thêm các lỗi xác thực (`403`), kích thước ảnh không hợp lệ (`413`), định dạng truyền không phù hợp (`415`) và lỗi xác minh/ghi ảnh. 

### 6.5. Gói trạng thái (WebSocket `/ws` và `GET /api/state`)

```jsonc
{
  "clock_valid": true,  "rtc_ok": true,
  "seconds": 38516,                 // số giây từ 0 giờ → 10:41:56
  "date": 20261223,
  "tab": 2,                        // 0 CLOCK · 1 ALARM · 2 FOCUS · 3 ENV · 4 WIFI · 5 SETTINGS
  "alarm_h": 18, "alarm_m": 6, "enabled": true, // A1, tương thích API cũ
  "alarms": [
    {"slot": 1, "hour": 18, "minute": 6, "enabled": true, "present": true},
    {"slot": 2, "hour": 7, "minute": 0, "enabled": true, "present": true}
    // ... các khung còn lại đến A8
  ],
  "next_alarm": 1, "alarm_count": 2,  // next_alarm = 0 nếu không có lịch sắp tới
  "ring": false, "snooze": false, "ring_mask": 0, "snooze_mask": 0,
  "focus_min": 30, "remaining": 1792, "total": 1800,
  "focus": 2,                       // 0 READY · 1 RUNNING · 2 PAUSED · 3 DONE
  "focus_alert": false,
  "env_ok": true, "temp": 29.3, "hum": 71.6,
  "ui_volume": 20, "alarm_volume": 100, "alarm_hz": 3000,
  "encoder_reversed": false,
  "firmware": "6.3.0", "firmware_slot": "ota_0",
  "ota_available": true, "ota_open": false, "ota_seconds": 0,
  "ota_max": 2031616, "ota_busy": false
}
```

> Ví dụ minh họa cấu trúc gói V6.3, mở rộng từ dữ liệu dashboard cũ; danh sách thực tế có 8 khung và không chứa chú thích `//`. Hai mặt nạ `ring_mask` và `snooze_mask` dùng một bit cho mỗi báo thức, bit 0 tương ứng A1.

> **Bảo mật:** dashboard điều khiển thông thường không có xác thực riêng và HTTPS, chỉ nên dùng trong mạng tin cậy. Mật khẩu điểm phát là giá trị cố định trong mã nguồn để demo — **nên đổi trước khi sử dụng thật**. OTA yêu cầu mã 8 chữ số mở trực tiếp trên OLED, có hiệu lực 3 phút, dùng một lần và tự khóa sau 5 lần nhập sai; mã không được trả về qua API trạng thái. Cơ chế hiện tại chưa sử dụng firmware ký số, không mở cổng OTA ra Internet.

## 7. Lưu trạng thái khi mất nguồn

| Dữ liệu | Nơi lưu | Cơ chế ghi | Khi cấp nguồn lại |
|---|---|---|---|
| Giờ, ngày | DS3231 (pin dự phòng) | Khi đồng bộ từ web | Đọc lại; nếu cờ OSF bật thì yêu cầu đồng bộ |
| 8 báo thức: giờ, phút, tồn tại, bật/tắt | NVS `clockstate/alarms_v1` | Khi thay đổi, gom 750 ms | Khôi phục danh sách; lịch hoãn/chuông đang reo không được khôi phục |
| Âm lượng, chiều encoder, tần số chuông | NVS `clockstate/audio_v1`, `tone_v1` | Khi thay đổi, gom 750 ms | Khôi phục cài đặt |
| FOCUS: số phút, giây còn lại, trạng thái | NVS `clockstate` | Khi đổi trạng thái; khi đang chạy: mỗi lần lệch ≥ 30 s | `RUNNING` → `PAUSED`, người dùng tự tiếp tục |
| SSID / mật khẩu router | NVS `clockweb` | Sau khi kết nối thành công | Tự kết nối lại, thử lại mỗi 15 s |

Bản ghi `state_v1` dài 28 byte (7 trường `uint32`: phiên bản, giờ, phút, bật báo thức A1, số phút FOCUS, số giây còn lại, trạng thái FOCUS) được giữ để tương thích firmware cũ. Danh sách 8 báo thức mới lưu trong `alarms_v1` (36 byte: phiên bản và 8 bản ghi 4 byte). Lần đầu nâng cấp V6.3, báo thức cũ được nhập vào A1 nếu chưa có danh sách mới. Phiên đang chạy được khôi phục ở trạng thái tạm dừng để thời gian tắt máy không bị tính là thời gian học.

## 8. Build và nạp firmware

**Yêu cầu:** [ESP-IDF v5.3.1](https://docs.espressif.com/projects/esp-idf/en/v5.3.1/esp32c3/get-started/index.html), kit ESP32-C3 có flash 4 MB, cáp USB cho lần nạp đầu tiên hoặc khi chuyển từ bảng phân vùng cũ.

### 8.1. Nạp lần đầu qua USB

```bash
git clone https://github.com/dungphung27/desk-alarm.git
cd desk-alarm

# Mở terminal ESP-IDF (hoặc chạy export.sh / export.bat)
idf.py build
idf.py -p <CỔNG> flash monitor     # ví dụ: COM5 trên Windows, /dev/ttyUSB0 trên Linux
```

- Không cần `idf.py set-target esp32c3`: `sdkconfig` đã đặt sẵn target. Chạy lệnh này sẽ tạo lại `sdkconfig` từ `sdkconfig.defaults` và có thể làm mất thiết lập hiện tại.
- WebSocket cần `CONFIG_HTTPD_WS_SUPPORT=y` (đã có trong `sdkconfig.defaults`).
- Thoát monitor bằng `Ctrl + ]`.

| Mục | Giá trị |
|---|---|
| Framework | ESP-IDF v5.3.1 |
| Target | `esp32c3` |
| Ngôn ngữ | C++17 |
| Flash | 4 MB (flash vật lý đã xác nhận); bảng phân vùng OTA tùy chỉnh |

### 8.2. Cập nhật qua Wi-Fi (OTA)

V6.2 trở lên sử dụng bảng phân vùng `partitions.csv`:

| Phân vùng | Offset | Kích thước |
|---|---:|---:|
| `nvs` | 0x9000 | 24 KiB |
| `phy_init` | 0xF000 | 4 KiB |
| `ota_0` | 0x10000 | 1984 KiB |
| `ota_1` | 0x200000 | 1984 KiB |
| `otadata` | 0x3F0000 | 8 KiB |

Hai phân vùng ứng dụng luân phiên chạy và nhận firmware mới. Khi chuyển từ firmware trước V6.2 (single app) phải nạp đầy đủ bootloader, bảng phân vùng và ứng dụng qua USB một lần; nên sao lưu NVS trước khi chuyển đổi. Không dùng `erase-flash` nếu cần giữ dữ liệu. Vùng NVS giữ nguyên địa chỉ và kích thước so với bản cũ.

Sau khi thiết bị đã có OTA:

1. Chỉnh sửa mã nguồn trên máy tính, giữ cấu hình phân vùng và project name `oled_test`. Tăng `PROJECT_VER` trong `CMakeLists.txt` khi muốn phân biệt phiên bản.
2. Chạy `idf.py build`; sử dụng file `build/oled_test.bin`, không tải bootloader, bảng phân vùng hay merged image.
3. Tạm dừng FOCUS và xác nhận các thông báo đang hoạt động. Trên OLED vào **SET → OTA UPDATE**, nhấn encoder lấy mã 8 chữ số.
4. Trong dashboard mở mục **Firmware**, chọn file ứng dụng, nhập mã và bắt đầu cập nhật.
5. Đợi thiết bị kiểm tra ảnh, khởi động lại và kết nối Wi-Fi. Kiểm tra phiên bản cùng phân vùng đang chạy trên dashboard.

```bash
idf.py build
# Hoặc nạp qua terminal từ máy kết nối cùng mạng với đồng hồ:
IP=192.168.4.1  # thay bằng IP STA nếu dùng router
read -rsp 'Ma OTA: ' PIN; echo
curl --fail-with-body --max-time 260 \
  -H "X-OTA-Code: ${PIN}" \
  -H "Content-Type: application/octet-stream" \
  --data-binary @build/oled_test.bin "http://${IP}/api/ota"
unset PIN
```

Firmware dùng các API `esp_ota_begin`, `esp_ota_write`, `esp_ota_end`, `esp_ota_set_boot_partition`. Chỉ chọn phân vùng khởi động mới sau khi file vượt qua kiểm tra. Bootloader được cấu hình hỗ trợ rollback; ứng dụng xác nhận trạng thái sau khi khởi tạo các thành phần chính (OLED, NVS, AppTask và Web Server). Không ngắt nguồn trong quá trình cập nhật; giữ cáp USB để phục hồi nếu cần.

### 8.3. Kiểm tra logic

```bash
bash tests/host/run.sh
node --check main/web/app.js
```

Bộ kiểm thử host kiểm tra máy trạng thái, nhiều báo thức, báo thức trùng giờ, hoãn/tắt, khôi phục dữ liệu phiên bản cũ, lịch và chuyển ngày, đảo chiều encoder, âm thanh và luồng OTA với ESP-IDF được mô phỏng. Các bài kiểm tra này không thay thế việc kiểm tra OTA, mức âm thanh và vận hành thực tế trên ESP32-C3.

## 9. Cấu hình

Các hằng số chính trong [`main/app_config.hpp`](main/app_config.hpp):

| Macro | Mặc định | Ý nghĩa |
|---|---|---|
| `FOCUS_DEFAULT_MIN` | `25` | Thời lượng FOCUS mặc định (phút) |
| `SNOOZE_SECONDS` | `300` | Thời gian hoãn chuông (giây) |
| `SENSOR_PERIOD_MS` | `5000` | Chu kỳ đọc DHT22 |
| `BUTTON_DEBOUNCE_US` | `25000` | Chống dội nút (µs) |
| `BUTTON_HOLD_US` | `800000` | Ngưỡng nhấn giữ (µs) |
| `I2C_FREQ` | `400000` | Tần số bus I²C cho OLED (Hz) |
| `ENCODER_STEPS` / `ENCODER_DIR` | `4` / `1` | Số cạnh mỗi nấc, chiều quay cơ sở |
| `ENCODER_REVERSED_DEFAULT` | `0` | Đảo chiều encoder mặc định; có thể đổi qua SET/Web |
| `BUZZER_ACTIVE` | `0` | Buzzer thụ động, điều khiển LEDC PWM |
| `UI_VOLUME_DEFAULT` / `ALARM_VOLUME_DEFAULT` | `20` / `100` | Âm lượng hiệu ứng / cảnh báo mặc định (%) |
| `ALARM_HZ_DEFAULT` | `3000` | Tần số báo thức và Focus mặc định (Hz) |
| `ALARM_HZ_MIN` / `ALARM_HZ_MAX` | `1500` / `6000` | Dải điều chỉnh tần số âm báo (Hz) |
| `ENABLE_RTC`, `ENABLE_DHT22`, `ENABLE_BUZZER`, `ENABLE_EXTERNAL_BUTTON` | `1` | Bật/tắt từng khối phần cứng |
| `WEB_KEEP_AP` | `1` | Giữ điểm phát khi đã kết nối router |
| `WEB_RETRY_MS` | `15000` | Chu kỳ thử kết nối lại router |
| `ALERT_FRAME_MS` | `150` | Chu kỳ khung hiệu ứng cảnh báo (ms) |

Số báo thức được đặt trong `main/core/app_state.hpp` (`ALARM_SLOTS = 8`). Các giá trị đã lưu trong NVS được ưu tiên hơn giá trị mặc định. Âm lượng 0% tắt tiếng; 100% tương ứng duty PWM 50%, không có nghĩa tăng điện áp GPIO hay độ lớn âm thanh tuyến tính.

## 10. Cấu trúc thư mục

```
desk-alarm/
├── CMakeLists.txt
├── sdkconfig / sdkconfig.defaults
├── partitions.csv           bảng phân vùng flash 4 MB hỗ trợ OTA
├── main/
│   ├── app_config.hpp        chân GPIO, thời gian, giá trị mặc định
│   ├── main.cpp              app_main: khởi tạo driver, hàng đợi, tạo 8 tác vụ
│   ├── core/                 app_state, app_events, app_fsm, alarm_schedule, calendar
│   ├── drivers/              i2c_bus, oled (SSD1309), ds3231, dht22, encoder, buzzer
│   ├── tasks/                input, clock (RTCTask), sensor, display, alarm
│   ├── services/             wifi_service, web_server, storage_service, ota_service, ota_gate
│   ├── graphics/             framebuffer, màn hình cảnh báo
│   └── web/                  index.html, style.css, app.js (nhúng vào firmware)
├── tests/host/              kiểm thử logic và mô phỏng OTA trên máy tính
└── docs/
    ├── images/               sơ đồ và ảnh dùng trong README
    └── drawio/               file nguồn sơ đồ, mở bằng draw.io
```

## 11. Nhóm thực hiện

| STT | Họ và tên | MSSV | Nhiệm vụ |
|:-:|---|---|---|
| 01 | **Phùng Đức Dũng** (nhóm trưởng) | 106230040 | Kiến trúc firmware FreeRTOS, AppTask và máy trạng thái, tích hợp hệ thống |
| 02 | Nguyễn Thành Tài | 106230026 | Thiết kế PCB, nối dây, khối nguồn, vỏ hộp |
| 03 | Trần Đăng Duy | 106230042 | Wi-Fi AP + STA, web server, dashboard, WebSocket |
| 04 | Đặng Công Thắng | 106230061 | Driver OLED, DS3231, DHT22, encoder; giao diện OLED; NVS; kiểm thử |

## 12. Tài liệu tham khảo

1. Espressif Systems – *ESP32-C3 Series Datasheet*; *ESP-IDF Programming Guide v5.3*.
2. Analog Devices (Maxim Integrated) – *DS3231 Extremely Accurate I²C-Integrated RTC/TCXO/Crystal*.
3. Solomon Systech – *SSD1309 128×64 Dot Matrix OLED Segment/Common Driver*.
4. Aosong – *AM2302 (DHT22) Digital Temperature and Humidity Sensor*.
5. R. Barry – *Mastering the FreeRTOS Real Time Kernel – A Hands-On Tutorial Guide*.
6. Espressif Systems – [Over The Air Updates (OTA), ESP-IDF v5.3.1 for ESP32-C3](https://docs.espressif.com/projects/esp-idf/en/v5.3.1/esp32c3/api-reference/system/ota.html).
