# Hệ thống khóa cửa RFID và cập nhật firmware OTA

![Platform](https://img.shields.io/badge/Platform-STM32F103%20%7C%20ESP32-blue.svg)
![RTOS](https://img.shields.io/badge/RTOS-FreeRTOS-green.svg)
![Language](https://img.shields.io/badge/Language-C%20%7C%20C%2B%2B%20%7C%20HTML%2FJS-orange.svg)

Hệ thống nhúng sử dụng vi điều khiển **STM32F103C8T6** để giao tiếp với đầu đọc thẻ RFID, bàn phím ma trận, màn hình OLED, servo đóng/mở chốt và LED báo trạng thái. Một **ESP32 WROOM** tạo điểm truy cập Wi-Fi, cung cấp giao diện web và cập nhật firmware OTA cho STM32.

## Mục tiêu và chức năng

- Mở khóa bằng thẻ RFID đã đăng ký hoặc mật khẩu người dùng.
- Quản lý lưu trữ thẻ và mật khẩu bằng bàn phím; dữ liệu được lưu trong bộ nhớ Flash của STM32 nên không bị mất khi ngắt nguồn.
- Điều khiển Servo đóng/mở chốt cửa, hiển thị trạng thái trên OLED và báo trạng thái, cảnh báo qua LED.
- Tải file firmware `.bin` qua giao diện Web của ESP32, sau đó nạp xuống STM32 qua UART bằng ROM bootloader.
- Theo dõi tiến trình nạp, kết quả kiểm tra và nhật ký hoạt động trực tiếp trên trình duyệt.

## Kiến trúc tổng thể

![Sơ đồ kiến trúc hệ thống](Image/So_do_he_thong.png)

ESP32 và STM32 đảm nhiệm hai vai trò tách biệt: ESP32 phụ trách giao tiếp mạng và cập nhật firmware, còn ứng dụng khóa cửa và logic xác thực chạy độc lập trên STM32. Giao diện Web được nhúng trực tiếp vào firmware ESP32 từ file `ESP32_OTA/src/index.html` trong quá trình biên dịch.

## Luồng cập nhật firmware

1. ESP32 khởi động Wi-Fi ở chế độ Access Point và khởi tạo hệ thống LittleFS.
2. Kết nối điện thoại hoặc máy tính tới mạng `STM32_OTA_ESP32`, sau đó mở trình duyệt tại địa chỉ `http://192.168.4.1`.
3. Chọn file firmware STM32 dạng `.bin` và tải lên. ESP32 lưu tạm vào LittleFS, kiểm tra dung lượng rồi cập nhật thành `/firmware.bin`; giao diện hiển thị kích thước, mã CRC32 và kết quả kiểm tra bảng vector.
4. Chọn thao tác nạp tương ứng:
   - **Nạp và chạy chương trình**: Nạp firmware, xác minh dữ liệu rồi reset STM32 để chạy ứng dụng mới.
   - **Chỉ nạp (kiểm tra)**: Nạp và xác minh dữ liệu; sau đó STM32 vẫn ở ROM bootloader. Chọn **Chạy chương trình** để chạy firmware vừa nạp.
   - **Chạy chương trình**: Kiểm tra bảng vector của ứng dụng hiện có trong Flash rồi reset STM32 để chạy.
   - **Reset STM32**: Gửi tín hiệu reset phần cứng để khởi động lại STM32.
5. ESP32 kéo chân `BOOT0` lên mức cao để đưa STM32 vào ROM bootloader, kích reset, đồng bộ bằng byte `0x7F`, kiểm tra Device ID `0x0410`, xóa các trang Flash cần thiết, ghi theo từng khối tối đa 256 byte và đọc ngược lại để đối chiếu. Mã CRC32 của dữ liệu đã ghi cũng được so khớp với file firmware gốc.

### Cơ chế giao tiếp ROM Bootloader (STM32 AN3155)

ESP32 giao tiếp trực tiếp với bộ nạp khởi động tích hợp sẵn trong vùng nhớ hệ thống (System Memory) của STM32F103 thông qua chuẩn **UART 115200 bps, khung truyền 8E1** (8 bit dữ liệu, 1 bit kiểm tra chẵn *Even Parity*, 1 bit dừng).

#### 1. Quy tắc phản hồi & Toàn vẹn gói tin
- **Tín hiệu phản hồi xác nhận (`ACK` / `NACK`):** Những địa chỉ hoặc gói dữ liệu gửi từ ESP32 xuống đều được STM32 phản hồi bằng 1 byte trạng thái:
  - **`ACK` (`0x79`):** Gói tin hợp lệ, checksum khớp, STM32 sẵn sàng thực hiện bước tiếp theo.
  - **`NACK` (`0x1F`):** Lỗi khung truyền, sai checksum hoặc địa chỉ không hợp lệ; ESP32 lập tức dừng quy trình nạp và báo lỗi lên giao diện Web.
- **Bảo vệ chống nhiễu:** Mỗi mã lệnh gồm **2 byte** (`[CMD]` và byte đảo bit `[~CMD]`, thỏa mãn `CMD ^ ~CMD = 0xFF`). Các khung truyền địa chỉ và dữ liệu đều đính kèm **1 byte Checksum (XOR)** ở cuối để STM32 kiểm tra trước khi thực thi.

#### 2. Trình tự nạp firmware
1. **Vào chế độ Bootloader:** ESP32 kéo chân `BOOT0 = 1`, kích xung thấp rồi nhả chân `NRST` để STM32 khởi động vào System Memory.
2. **Đồng bộ tốc độ (Auto-baud):** ESP32 gửi byte `0x7F`. STM32 tự động đo độ rộng xung để đồng bộ baudrate và phản hồi **`ACK` (`0x79`)**.
3. **Kiểm tra định danh chip (`Get ID` – `0x02 0xFD`):** STM32 trả về `ACK`, gửi mã `0x0410` (dòng STM32F103 Medium-density) và kết thúc bằng `ACK`.
4. **Xóa trang bộ nhớ (`Erase` – `0x43 0xBC`):** ESP32 gửi danh sách các trang Flash (mỗi trang 1 KiB) cần xóa kèm byte XOR checksum; STM32 xóa Flash và trả về `ACK`.
5. **Ghi dữ liệu (`Write Memory` – `0x31 0xCE`):** Chia file `.bin` thành từng khối tối đa **256 byte**. Với mỗi khối, ESP32 gửi địa chỉ đích 4 byte (+ XOR) → chờ `ACK` → gửi số lượng byte, dữ liệu và XOR checksum → chờ `ACK`.
6. **Đọc lại xác minh (`Read Memory` – `0x11 0xEE`):** ESP32 đọc ngược từng vùng Flash vừa ghi, đối chiếu từng byte và tính lại **CRC32** để đảm bảo khớp hoàn toàn với file nguồn.
7. **Thoát Bootloader:** ESP32 kéo `BOOT0 = 0` và kích xung `NRST` để STM32 khởi chạy chương trình ứng dụng tại địa chỉ `0x08000000`.

## Luồng cập nhật firmware

1. ESP32 khởi động Wi-Fi ở chế độ Access Point và khởi tạo hệ thống LittleFS.
2. Kết nối điện thoại hoặc máy tính tới mạng `STM32_OTA_ESP32`, sau đó mở trình duyệt tại địa chỉ `http://192.168.4.1`.
3. Chọn file firmware STM32 dạng `.bin` và tải lên. ESP32 lưu tạm vào LittleFS, kiểm tra dung lượng rồi cập nhật thành `/firmware.bin`; giao diện hiển thị kích thước, mã CRC32 và kết quả kiểm tra bảng vector.
4. Chọn thao tác nạp tương ứng:
  - **Nạp và chạy chương trình**: Nạp firmware, xác minh dữ liệu rồi reset STM32 để chạy ứng dụng mới.
  - **Chỉ nạp (kiểm tra)**: Nạp và xác minh dữ liệu; sau đó STM32 vẫn ở ROM bootloader. Chọn **Chạy chương trình** để chạy firmware vừa nạp.
  - **Chạy chương trình**: Kiểm tra bảng vector của ứng dụng hiện có trong Flash rồi reset STM32 để chạy.
  - **Reset STM32**: Gửi tín hiệu reset phần cứng để khởi động lại STM32.
5. ESP32 kéo chân `BOOT0` lên mức cao để đưa STM32 vào ROM bootloader, kích reset, đồng bộ bằng byte `0x7F`, kiểm tra Device ID `0x0410`, xóa các trang Flash cần thiết, ghi theo từng khối tối đa 256 byte và đọc ngược lại để đối chiếu. Mã CRC32 của dữ liệu đã ghi cũng được so khớp với file firmware gốc.

## Luồng hoạt động khóa cửa

Firmware trên STM32 chạy hệ điều hành thời gian thực FreeRTOS với 4 task chính: `Task_Keypad` quét bàn phím mỗi 20 ms; `Task_RFID` đọc thẻ từ RC522 mỗi 100 ms và tự động thử khởi tạo lại khi module mất kết nối; cả hai đẩy sự kiện vào Queue. `Task_Access` xử lý logic xác thực bằng máy trạng thái (FSM), còn `Task_Display` phụ trách cập nhật màn hình OLED và điều khiển LED. Queue và Event Group được dùng để đồng bộ dữ liệu, đánh thức task xử lý ngay khi có sự kiện mà không gây chờ bận.

- Tại màn hình chờ, quẹt thẻ đã đăng ký hoặc nhập mật khẩu người dùng rồi nhấn `#` để mở cửa.
- Nếu bộ nhớ chưa lưu thẻ nào, thẻ đầu tiên được quẹt sẽ tự động đăng ký làm thẻ hợp lệ đầu tiên.
- Nhập mật khẩu Admin để mở menu: Nhấn `1` để thêm thẻ, `2` để xóa thẻ, `3` để đổi mật khẩu User/Admin (khi thêm hoặc xóa thẻ, quẹt thẻ tương ứng tại đầu đọc).
- Mật khẩu gồm 4–8 chữ số; phím `*` để xóa lùi, `#` để xác nhận, `D` để hủy hoặc quay lại.
- Khi xác thực thành công, Servo mở chốt trong khoảng 3 giây rồi tự động đóng lại; hệ thống chờ thêm 1 giây trước khi nhận lượt thao tác kế tiếp.
- Sau 3 lần xác thực sai liên tiếp, hệ thống khóa thao tác trong 10 giây và nhấp nháy LED cảnh báo.
- Thời gian chờ nhập liệu tối đa là 10 giây; menu Admin tự động thoát sau 30 giây không có thao tác.

## Phần cứng và chân kết nối

### ESP32 ↔ STM32F103C8T6

| Tín hiệu | ESP32 | STM32F103C8T6 | Ghi chú |
| :--- | :---: | :---: | :--- |
| **UART TX → RX** | `GPIO17` (UART2 TX) | `PA10` (USART1 RX) | Truyền lệnh & dữ liệu bootloader |
| **UART RX ← TX** | `GPIO16` (UART2 RX) | `PA9` (USART1 TX) | Nhận phản hồi & dữ liệu xác minh |
| **BOOT0** | `GPIO4` | `BOOT0` | Chọn chế độ khởi động ROM bootloader |
| **NRST** | `GPIO5` | `NRST` | Kích xung reset phần cứng cho STM32 |
| **Chuẩn giao tiếp** | `115200, 8E1` | `USART1 Bootloader` | 8 data bits, Even parity, 1 stop bit |
| **GND chung** | `GND` | `GND` | Nối chung giữa hai board |

### Kết nối ngoại vi trên STM32F103C8T6

| Ngoại vi | Chuẩn giao tiếp | Chân kết nối & Cấu hình |
| :--- | :--- | :--- |
| **RFID RC522** | `SPI1` | `PA5` (SCK), `PA6` (MISO), `PA7` (MOSI), `PA4` (CS), `PB0` (RST) |
| **OLED** | `I2C1` | `PB6` (SCL), `PB7` (SDA) — Địa chỉ `0x78` |
| **Servo** | `PWM` (`TIM3_CH4`) | `PB1` — Tần số xung `50 Hz` |
| **LED** | `GPIO Output` | `PC14` |
| **Keypad 4×4** | `GPIO Quét ma trận` | **Hàng (Rows):** `PB12` – `PB15`<br>**Cột (Cols):** `PA8`, `PA11`, `PA12`, `PA15` |

> **Lưu ý nguồn:** Nối chung `GND` giữa STM32, ESP32 và nguồn ngoài. Servo cần nguồn `5V` phù hợp; không cấp Servo trực tiếp từ chân `3.3V` của vi điều khiển.

## Cấu trúc thư mục

```text
.
├── ESP32_OTA/
│   ├── platformio.ini              # Cấu hình PlatformIO cho ESP32
│   └── src/
│       ├── main.cpp                # Wi-Fi AP, HTTP API, LittleFS và UART bootloader
│       └── index.html              # Giao diện Web OTA được nhúng vào firmware
└── STM32F103_RTOS/
    ├── Src/main.c                  # Ứng dụng khóa cửa và khởi tạo các task FreeRTOS
    ├── BSP/                        # Driver Keypad, RC522, OLED, Servo, LED, Flash store
    ├── Inc/                        # File cấu hình hệ thống và FreeRTOS
    ├── FreeRTOS/                   # Nhân FreeRTOS và port GCC Cortex-M3
    ├── Drivers/                    # Thư viện CMSIS và STM32 Standard Peripheral Library
    ├── Makefile                    # Script biên dịch firmware STM32
    └── STM32F103C8Tx_FLASH.ld      # Linker script phân vùng bộ nhớ Flash/RAM
```

## Biên dịch

### Firmware STM32

Yêu cầu cài đặt GNU Arm Embedded Toolchain (`arm-none-eabi-gcc`, `objcopy`, `size`) và GNU Make. Di chuyển vào thư mục `STM32F103_RTOS` và chạy lệnh:

```sh
make
```

Quá trình biên dịch tạo ra các file trong thư mục `Build/` gồm `Build/firmware.elf`, `Build/firmware.hex` và `Build/firmware.bin`. File `.bin` được dùng để tải lên giao diện Web của ESP32.

### Firmware ESP32

Cài đặt PlatformIO (CLI hoặc extension trên VS Code), mở thư mục `ESP32_OTA` và thực thi các lệnh:

```sh
pio run
pio run -t upload
pio device monitor
```

Project sử dụng framework Arduino với tốc độ Serial Monitor là `115200` baud. Thông số mạng Wi-Fi mặc định được cấu hình trong `ESP32_OTA/src/main.cpp`:

| Cấu hình | Giá trị hiện tại |
| :--- | :--- |
| **SSID** | `STM32_OTA_ESP32` |
| **Mật khẩu** | `stm32ota123` |
| **Địa chỉ truy cập** | `http://192.168.4.1` |

## Lưu ý bộ nhớ và cấu hình

- Chương trình được cấu hình cho vi điều khiển STM32F103C8 với bộ nhớ Flash 64 KiB, RAM 20 KiB; địa chỉ bắt đầu nạp ứng dụng là `0x08000000`.
- File `STM32F103_RTOS/BSP/Src/store.c` lưu danh sách thẻ RFID và mật khẩu tại trang Flash cuối, bắt đầu từ `0x0800FC00` (1 KiB). ESP32 xóa các trang Flash tương ứng với kích thước firmware khi nạp; file `.bin` lớn hơn 63 KiB có thể ghi đè vùng dữ liệu này. Để bảo toàn dữ liệu, cần dành riêng trang cuối trong linker script và giới hạn dung lượng OTA tối đa 63 KiB.
- Mật khẩu mặc định trong mã nguồn: User là `1234`, Admin là `9999`.

## Công nghệ sử dụng

- **ESP32:** Arduino Core, Wi-Fi SoftAP, `WebServer`, `LittleFS`, UART Hardware.
- **STM32F103C8T6:** Nhân ARM Cortex-M3, FreeRTOS, CMSIS, STM32 Standard Peripheral Library (SPL).
- **Giao thức & Ngoại vi:** STM32 UART ROM Bootloader, kiểm tra toàn vẹn CRC32, giao tiếp I2C (OLED) và SPI (RC522).