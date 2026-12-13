# Hệ Thống Ổ Khóa Thông Minh IoT (Smart Lock IoT)

Dự án **Ổ khóa thông minh (Smart Lock)** chạy trên phần cứng thực tế với **Arduino Nano V3.0 (ATmega328P)** kết hợp **IoT Telegram Gateway (Python)** giúp mở cửa, cài đặt thông số lưu bộ nhớ EEPROM và giám sát an ninh từ xa qua điện thoại.

---

## 1. Cấu Trúc Thư Mục

```text
project/
├── .gitignore                 # Bỏ qua thư mục build .pio, cache Python và file token bí mật
├── platformio.ini             # Cấu hình PlatformIO cho Arduino Nano (nanoatmega328new)
├── src/
│   └── main.cpp               # Firmware điều khiển phần cứng (Keypad, RFID, Servo, LCD, EEPROM)
├── telegram_gateway.py        # Cầu nối IoT giữa Arduino Nano (USB Serial) và Telegram Bot
├── Chay_Khoa_Thong_Minh.bat   # Trình khởi chạy nhanh Telegram Gateway trên Windows
├── bot_config.example.json    # Mẫu cấu hình Telegram Bot Token
├── requirements.txt           # Các thư viện Python cần thiết (pyserial, requests)
└── README.md                  # Tài liệu hướng dẫn dự án
```

---

## 2. Sơ Đồ Đấu Nối Phần Cứng (Arduino Nano)

| Linh kiện | Chân linh kiện | Chân Arduino Nano | Ghi chú |
| :--- | :--- | :--- | :--- |
| **LCD 1602 I2C** | GND / VCC | GND / 5V | Nguồn I2C |
| | SDA / SCL | **A4** / **A5** | Giao tiếp I2C (`0x27`) |
| **Keypad 4x4** | R1..R4 | **D2, D3, D4, D5** | Hàng ma trận |
| | C1..C4 | **D7, D6, D8, D9** | Cột ma trận (đã hiệu chỉnh phần mềm) |
| **RFID-RC522** | SDA (SS) | **D10** | SPI Chip Select |
| | MOSI / MISO / SCK | **D11 / D12 / D13** | Giao tiếp SPI phần cứng |
| | 3.3V & RST | **3V3** | **Bắt buộc dùng nguồn 3.3V, không cắm 5V** |
| | GND | GND | Nguồn âm |
| **Servo SG90 (180°)** | Tín hiệu (Cam) | **A1** | Khóa (`0°`) / Mở (`90°`) |
| | Đỏ / Nâu | 5V / GND | Nguồn Servo |
| **Còi Buzzer 5V** | (+) / (-) | **A2** / GND | Âm thanh phản hồi & báo động |
| **LED Xanh lá** | Anode (+) / Cathode (-) | **A3** / GND | Đèn báo trạng thái mở cửa |
| **Nút nhấn cơ** | 2 chân nút nhấn | **A0** / GND | Mở cửa từ bên trong (`INPUT_PULLUP`) |

---

## 3. Tính Năng Chính

1. **Đa phương thức mở khóa**:
   - **Thẻ từ RFID-RC522**: Nhận diện danh sách thẻ hợp lệ (`AUTH_CARDS`), cảnh báo nếu quẹt thẻ lạ.
   - **Mật khẩu Keypad 4x4**: Nhập mật khẩu (mặc định `123456`) + `*` để mở, `#` để xóa.
   - **Nút nhấn bên trong**: Ấn nút cơ nối chân `A0` để mở cửa khẩn cấp từ trong nhà.
   - **Điều khiển từ xa qua Telegram**: Bấm nút **`MỞ CỬA TỪ XA`** hoặc gửi `/unlock`, `/status`.
2. **Lưu cấu hình vĩnh viễn vào EEPROM**:
   - Phím **`A`**: Đổi mật khẩu (4–8 chữ số, yêu cầu nhập mật khẩu cũ).
   - Phím **`B`**: Tùy chỉnh thời gian tự động khóa cửa (2–30 giây, mặc định `5s`).
3. **Chống dò mật khẩu & Cảnh báo IoT**:
   - Sai mật khẩu hoặc quẹt thẻ lạ liên tiếp **5 lần** $\rightarrow$ khóa hệ thống **60 giây** và hú còi.
   - Tự động gửi thông báo trạng thái mở/khóa cửa và cảnh báo xâm nhập theo thời gian thực về Telegram.

---

## 4. Hướng Dẫn Cài Đặt & Chạy

### Bước 1: Nạp firmware cho Arduino Nano
Mở thư mục dự án bằng VS Code có cài **PlatformIO IDE**, cắm Arduino Nano qua cáp USB và chạy:
```bash
pio run -t upload
```

### Bước 2: Cấu hình và chạy IoT Telegram Gateway
1. Cài đặt thư viện Python:
   ```bash
   pip install -r requirements.txt
   ```
2. Tạo file `bot_config.json` từ `bot_config.example.json` và điền Token Bot lấy từ `@BotFather`:
   ```json
   {
     "bot_token": "YOUR_TELEGRAM_BOT_TOKEN_HERE"
   }
   ```
3. Chạy Gateway (tự động dò cổng `COM` của chip `CH340`):
   ```bash
   python telegram_gateway.py
   ```
   Hoặc trên Windows chỉ cần nhấp đúp file `Chay_Khoa_Thong_Minh.bat`.
