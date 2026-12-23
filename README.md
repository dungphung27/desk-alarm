# Smart Clock V6.3 — Curry
ESP32-C3 · ESP-IDF · C++17 · FreeRTOS. Nâng cấp từ firmware thực tế V5 PCB của nhóm. Không đổi PCB, sơ đồ dây hoặc driver RTC/OLED. V6.3 giữ nguyên cấu hình OTA của V6.2 với flash vật lý 4 MB đã xác nhận.

## 1. Nạp V6.3 qua OTA (không cần USB)

Yêu cầu: đồng hồ đã chạy V6.2 có OTA, flash thực 4 MB. V6.3 giữ nguyên partition table, project name và bootloader của V6.2.

```bash
cd ~/esp/esp_project/ktvxl
unzip ~/Downloads/smart_clock_v6_3.zip
cd smart_clock_v6_3
source ~/esp/esp-idf/export.sh
idf.py build
```

Tạm dừng Focus, acknowledge cảnh báo, đợi 1–2 giây để NVS lưu lại. Mở SET → OTA UPDATE trên V6.2, nhấn encoder lấy mã 8 chữ số. Mở Web firmware và tải `build/oled_test.bin`. Hoặc dùng terminal trên máy kết nối cùng mạng:

```bash
IP=192.168.4.1 # đổi thành IP STA hiện trên tab NET nếu không dùng AP
read -rsp 'Mã OTA (8 chữ số): ' PIN; echo
curl --fail-with-body --max-time 260 \
  -H "X-OTA-Code: ${PIN}" -H "Content-Type: application/octet-stream" \
  --data-binary @build/oled_test.bin "http://${IP}/api/ota"
unset PIN
```

Đợi khởi động lại, kết nối lại Wi-Fi và kiểm tra:
```bash
curl -s "http://${IP}/api/state" | python3 -c 'import json,sys;s=json.load(sys.stdin);print(s["firmware"],s["firmware_slot"])'
```
Phiên bản mong đợi 6.3.0 và slot luân phiên. Nếu V6.2 chưa được nạp đầy đủ bằng USB, OTA chưa thể hoạt động; thực hiện chuyển đổi USB theo README V6.2 trước. Không erase-flash. 
Bảng phân vùng 4 MB:
| Vùng | Offset | Kích thước |
|---|---:|---:|
| NVS | 0x9000 | 24 KiB |
| PHY | 0xF000 | 4 KiB |
| ota_0 | 0x10000 | 1984 KiB |
| ota_1 | 0x200000 | 1984 KiB |
| otadata | 0x3F0000 | 8 KiB |

## Cập nhật firmware qua Wi-Fi (những lần tiếp theo)

1. Sửa source code C++ trên máy tính; giữ nguyên phân vùng, project name `oled_test`, phần OTA và cấu hình flash. Có thể tăng `PROJECT_VER` trong CMakeLists.txt (tối thiểu 6.2).
2. Chạy `idf.py build` (chỉ build, không cần USB/flash). File cần tải là `build/oled_test.bin`, **không phải merged.bin, partition-table.bin, bootloader.bin hoặc file .cpp**.
3. Tạm dừng Focus, xác nhận thông báo nếu có. Trên OLED vào SET, xoay đến OTA UPDATE rồi nhấn encoder để mở mã 8 chữ số, hiệu lực 180 giây. Chờ NVS lưu 1–2 giây nếu vừa chỉnh cài đặt. Không chia sẻ mã.
4. Mở Web đồng hồ qua Wi-Fi (AP 192.168.4.1 hoặc IP router trong NET), mục Firmware. Chọn .bin, nhập mã từ OLED rồi bấm Cập nhật.
5. Chờ truyền/kiểm tra, thiết bị tự khởi động lại. Kết nối lại Wi-Fi nếu AP mất tạm thời, tải lại Web, kiểm tra phiên bản và slot.
6. Khi lần thử đầu tiên thành công, đổi PROJECT_VER thành 6.3.1, sửa một chi tiết giao diện nhỏ, build và thử OTA để xác nhận luân phiên ota_0/ota_1.

Luồng: trình duyệt → HTTP POST /api/ota (file nhị phân, header X-OTA-Code) → kiểm tra mã, kích thước, chip/project/version → stream vào slot không chạy → esp_ota_end kiểm tra ảnh → esp_ota_set_boot_partition → reboot. Bootloader rollback được bật; app xác nhận sau khi OLED, NVS, AppTask và Web Server khởi tạo. Nếu tự kiểm tra không đạt, yêu cầu rollback; reset trước xác nhận cũng có thể kích hoạt rollback. Luôn giữ cáp USB để cứu hộ nếu firmware có vấn đề; chưa thử phần này trên thiết bị thực. Không được thay bootloader, partition table hay cấu hình flash qua endpoint.
Mã mở khóa sinh ở thiết bị, 5 lần nhập sai tự khóa, chỉ dùng một lần; mã không truyền qua API trạng thái. HTTP cục bộ không mã hóa: chỉ cập nhật trên mạng Wi-Fi tin cậy, không mở port lên Internet. Chưa có Secure Boot/firmware ký số; kiểm tra tính toàn vẹn không đồng nghĩa xác thực chữ ký nhà phát hành. Không cung cấp trình biên dịch ESP-IDF chạy trên ESP32 — người dùng đã chọn build trên PC và upload .bin.

## 2. Điều khiển
- Nút PBS/BOOT: chuyển CLK → ALM → FOC → ENV → NET → SET → CLK.
- CLK: giờ HH:MM lớn, giây nhỏ bên phải, ngày/tháng/năm từ DS3231, giờ/trạng thái báo thức. Chỉ hiện thời gian Focus còn lại và tiến độ khi Focus đang chạy. Nhiệt độ và độ ẩm chỉ ở tab ENV. Ngày chưa hợp lệ hiện --/--/----; đồng bộ từ trình duyệt nếu RTC chưa được đặt. Nhấn encoder để chuyển nhanh đến ALM. Hiện giờ báo thức gần nhất đang bật.
- ALM: quản lý 8 khung báo thức ngày. Xoay chọn; nhấn để bật/tắt khung đã đặt, nhấn giữ để chỉnh giờ/phút/bật-tắt; nhấn khung trống để tạo. Nhấn từng bước xác nhận chỉnh; giữ hoặc nút ngoài để hủy chỉnh. Web hỗ trợ xóa khung.
- FOC: xoay đặt thời lượng khi chưa chạy; nhấn bắt đầu/tạm dừng/tiếp tục, giữ để reset. Focus vẫn chạy khi xem tab khác.
- ENV: xem nhiệt độ và độ ẩm chi tiết.
- NET: xem IP Web server và thông tin AP; nhấn encoder chuyển chi tiết AP/STA nếu đang kết nối router.
- SET: xoay chọn FX VOL, ALARM VOL, ENC DIR, ALARM HZ, OTA UPDATE. Nhấn vào mục âm lượng rồi xoay để tăng/giảm 5%, nhấn lần nữa thoát chỉnh. Giữ encoder hoặc nút chuyển tab để thoát. Với ENC DIR, nhấn để đổi NORM ↔ REV; chiều mới áp dụng cho tất cả menu. 
- Khi báo thức kêu: nhấn encoder để tắt, nút ngoài để snooze. Khi Focus hoàn thành: nhấn nút để xác nhận.
- Hiệu ứng feedback mặc định 20%, chuông 100% (bản cũ vẫn phục hồi mức đã lưu), 0% là tắt tiếng. Còi nhỏ khi xoay từng nấc/nhấn nút (giới hạn tần suất khi xoay nhanh). Xoay chỉnh ALARM VOL hoặc ALARM HZ phát âm thử tại tần số đã chọn. Mức mặc định 3000 Hz, dải 1500–6000 Hz. Chuông Focus phát 3 lượt dài hơn, báo thức lặp đến khi tắt/hoãn với các xung 1–1.4 giây. Mức điện áp vẫn không đổi.
- Cài đặt âm thanh/tần số/đảo encoder được ghi NVS sau khoảng 750 ms batching; đợi 1–2 giây trước khi tắt nguồn. Key state_v1 của V5 vẫn giữ nguyên (slot 1 và Focus); key alarms_v1 lưu 8 khung. Khi nâng cấp, báo thức cũ chuyển vào A1 nếu chưa có danh sách mới. Hoãn của mỗi báo thức độc lập trong RAM; không khôi phục chuông đang reo sau mất nguồn. Focus đang chạy được lưu mỗi 30 giây, khi mất nguồn mở lại ở trạng thái tạm dừng.

## 3. Web IoT
- Tab Báo thức: 8 khung A1–A8; đổi giờ, thêm, bật/tắt tức thì, xóa. Các báo thức lặp hằng ngày. Tắt chuông xóa cả các lượt hoãn đang chờ; hoãn 5 phút chỉ áp dụng các báo thức đang reo.
Mở tab NET, kết nối AP của đồng hồ và mở địa chỉ IP hiển thị (AP mặc định 192.168.4.1). Nếu đã nối router, dùng IP STA. WebSocket cập nhật dữ liệu; REST làm phương án dự phòng.
- Cài đặt: 2 slider âm lượng, slider tần số, đảo chiều, Lưu cài đặt; nút Thử hiệu ứng / Thử báo thức phát thử trên ESP32. Cần lưu trước khi thử.
- “Bật âm thanh Web” cho phép phát thêm chuông/click từ trình duyệt; mặc định tắt để không bị trình duyệt chặn autoplay. Âm thanh Web dùng cùng mức phần trăm nhưng khác phần cứng.
- Không thêm dịch vụ thời tiết Internet. T/RH hiển thị môi trường thực tế quanh đồng hồ, không phải dự báo ngoài trời.
- Web không có xác thực riêng, dùng trong mạng Wi-Fi tin cậy.

## 4. Sơ đồ chân giữ nguyên V5
| Linh kiện | GPIO |
|---|---|
| OLED SSD1309 2.42 inch, DS3231 I2C SDA | GPIO4 |
| OLED + DS3231 I2C SCL | GPIO5 |
| Encoder CLK | GPIO3 |
| Encoder DT | GPIO0 |
| Encoder SW | GPIO1 |
| RTC SQW | GPIO6 |
| DHT22 DATA | GPIO7 |
| Passive buzzer | GPIO10 |
| PBS-110 / nút ngoài | GPIO18 |
| BOOT board | GPIO9 |

Bus và mức logic 3.3V như thiết kế hiện có. GPIO18 dùng nút ngoài có thể xung đột với USB Serial/JTAG native; giữ phương pháp flash đã dùng ở V5. Giữ đúng rating và mạch đầu ra buzzer theo phần cứng thực tế. Firmware chỉ tạo PWM, không nâng công suất/amplitude GPIO.

## 5. Kiến trúc
InputTask → AppTask (FSM, đảo chiều và xử lý sự kiện) → DisplayTask / AlarmTask / StorageTask.
RTCTask + SensorTask → AppTask; NetworkTask / HTTP / WS gửi lệnh về AppTask. Mailbox audio chứa trạng thái chuông, mức âm lượng và id hiệu ứng; AlarmTask ưu tiên cảnh báo, không trì hoãn AppTask. DisplayTask bỏ qua truyền I2C nếu khung hình không đổi.
Buzzer thụ động LEDC 10-bit, duty 0–50%; chỉnh duty để thay đổi độ lớn cảm nhận chứ không phải công suất âm thanh tuyến tính. Còi piezo khác nhau có mức đáp ứng khác nhau; chỉnh thực tế trên board. 

## 6. Kiểm tra
```bash
bash tests/host/run.sh
node --check main/web/app.js
```
Host test kiểm tra FSM, encoder reversal, volume, focus, tương thích record NVS V5, alarm priority/mute, chuyển ngày qua nửa đêm, kiểm tra lịch 2000–2099 và hiển thị thanh progress có điều kiện. Hình mẫu từ renderer: tests/host/clock.png, clock_running.png, alarms.png và settings.png. Host test nhiều báo thức: trùng giờ, hoãn/tắt, sửa/xóa, lặp hằng ngày, tương thích dữ liệu cũ. Test OTA trên host dùng mock: khóa, mã hết hạn/sai, file sai dự án/phiên bản, file quá lớn/cụt, xác minh ảnh thất bại và thành công, boot confirmation/rollback. Không phải kiểm chứng flash thật. Đây là dữ liệu minh họa, không phải ảnh chụp thiết bị thật.
Môi trường tạo bản này không có ESP-IDF/toolchain RISC-V, chưa build firmware đích hoặc flash lên board. Kiểm tra thêm trên thiết bị: xoay cả hai chiều, volume 0/20/80/100%, chuông Focus và báo thức, trình duyệt, tắt nguồn mở lại.

## Tối ưu âm báo trên buzzer thật
- Tăng ALARM VOL lên 100% (mức tối đa PWM 50% duty tại GPIO10). Nếu đã lưu mức thấp hơn ở V6, cài đặt cũ vẫn được giữ, nên cần tăng thủ công.
- Dùng ALARM HZ và Thử báo thức để lần lượt thử 1500, 2000, 2500, 3000, 3500, 4000, 4500, 5000, 5500, 6000 Hz, chọn mức to nhất. Đáp ứng phụ thuộc cộng hưởng của buzzer thụ động.
- Phần mềm không thể tăng điện áp GPIO; nếu vẫn quá nhỏ cần kiểm tra loại buzzer, điện áp/dòng định mức, cách lắp vỏ và mạch driver tương thích. Không nối 5V trực tiếp vào GPIO ESP32.
