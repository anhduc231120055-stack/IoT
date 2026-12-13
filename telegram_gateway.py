"""
====================================================================
IoT SMART LOCK - TELEGRAM GATEWAY
Cầu nối Internet giữa Telegram Bot và Arduino Nano (COM3)
====================================================================
"""

import sys
import time
import json
import os
import threading
import serial
import serial.tools.list_ports
import requests
from datetime import datetime

# Đảm bảo in tiếng Việt không bị lỗi charmap trên Windows console
if sys.platform.startswith('win'):
    try:
        sys.stdout.reconfigure(encoding='utf-8')
        sys.stderr.reconfigure(encoding='utf-8')
    except Exception:
        pass

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
CONFIG_FILE = os.path.join(BASE_DIR, "bot_config.json")
CHATS_FILE = os.path.join(BASE_DIR, "registered_chats.json")

def load_bot_token():
    """Đọc Telegram Bot Token từ biến môi trường hoặc file bot_config.json."""
    env_token = os.environ.get("TELEGRAM_BOT_TOKEN", "").strip()
    if env_token:
        return env_token
    if os.path.exists(CONFIG_FILE):
        try:
            with open(CONFIG_FILE, "r", encoding="utf-8") as f:
                data = json.load(f)
                token = str(data.get("bot_token", "")).strip()
                if token and token != "YOUR_TELEGRAM_BOT_TOKEN_HERE":
                    return token
        except Exception as e:
            print(f"[ERROR] Không đọc được {CONFIG_FILE}: {e}")
    print("[ERROR] Thiếu Telegram Bot Token!")
    print("-> Hãy copy file bot_config.example.json thành bot_config.json và điền bot_token của bạn.")
    sys.exit(1)

BOT_TOKEN = load_bot_token()
BASE_URL = f"https://api.telegram.org/bot{BOT_TOKEN}"
DEFAULT_COM_PORT = None  # Tự động dò cổng COM của Arduino Nano (CH340)
BAUD_RATE = 9600

def detect_arduino_port():
    """Tự động tìm cổng COM của Arduino Nano (CH340 / USB-SERIAL)."""
    ports = list(serial.tools.list_ports.comports())
    for p in ports:
        desc = (p.description or "").upper()
        if "CH340" in desc or "USB-SERIAL" in desc or "ARDUINO" in desc:
            return p.device
    if ports:
        return ports[0].device
    return None

registered_chats = set()

def load_chats():
    global registered_chats
    if os.path.exists(CHATS_FILE):
        try:
            with open(CHATS_FILE, "r", encoding="utf-8") as f:
                registered_chats = set(json.load(f))
        except Exception as e:
            print(f"[ERROR] Could not load chats: {e}")

def save_chats():
    try:
        with open(CHATS_FILE, "w", encoding="utf-8") as f:
            json.dump(list(registered_chats), f)
    except Exception as e:
        print(f"[ERROR] Could not save chats: {e}")

def send_telegram_message(chat_id, text, reply_markup=None):
    url = f"{BASE_URL}/sendMessage"
    payload = {
        "chat_id": chat_id,
        "text": text,
        "parse_mode": "HTML"
    }
    if reply_markup:
        payload["reply_markup"] = json.dumps(reply_markup)
    try:
        requests.post(url, json=payload, timeout=10)
    except Exception as e:
        print(f"[ERROR] send_telegram_message: {e}")

def answer_callback_query(callback_query_id, text=None):
    url = f"{BASE_URL}/answerCallbackQuery"
    payload = {"callback_query_id": callback_query_id}
    if text:
        payload["text"] = text
    try:
        requests.post(url, json=payload, timeout=5)
    except Exception as e:
        print(f"[ERROR] answer_callback_query: {e}")

def broadcast_message(text):
    for cid in list(registered_chats):
        send_telegram_message(cid, text, get_main_keyboard())

def get_main_keyboard():
    return {
        "inline_keyboard": [
            [
                {"text": "🔓 MỞ CỬA TỪ XA", "callback_data": "cmd_unlock"}
            ],
            [
                {"text": "📊 KIỂM TRA TRẠNG THÁI", "callback_data": "cmd_status"},
                {"text": "ℹ️ TRỢ GIÚP", "callback_data": "cmd_help"}
            ]
        ]
    }

def get_reply_keyboard():
    return {
        "keyboard": [
            [{"text": "🔓 MỞ CỬA TỪ XA"}],
            [{"text": "📊 KIỂM TRA TRẠNG THÁI"}, {"text": "ℹ️ TRỢ GIÚP"}]
        ],
        "resize_keyboard": True,
        "is_persistent": True
    }

def set_bot_commands():
    url = f"{BASE_URL}/setMyCommands"
    commands = [
        {"command": "unlock", "description": "Mở khóa cửa từ xa"},
        {"command": "status", "description": "Kiểm tra trạng thái ổ khóa"},
        {"command": "help", "description": "Hướng dẫn sử dụng"}
    ]
    try:
        requests.post(url, json={"commands": commands}, timeout=5)
    except Exception as e:
        print(f"[ERROR] set_bot_commands: {e}")

class SerialBridge:
    def __init__(self, port, baud):
        self.port = port
        self.baud = baud
        self.ser = None
        self.active_port = None
        self.running = True

    def connect(self):
        while self.running:
            target_port = self.port or detect_arduino_port()
            if not target_port:
                print("[SERIAL] Chưa thấy Arduino Nano cắm vào máy tính. Đang chờ kết nối USB...")
                time.sleep(3)
                continue
            try:
                print(f"[SERIAL] Đang kết nối tới Arduino Nano trên cổng {target_port}...")
                self.ser = serial.Serial(target_port, self.baud, timeout=1)
                self.active_port = target_port
                time.sleep(2)  # Chờ Arduino Nano reset sau khi mở cổng Serial
                print(f"[SERIAL] ĐÃ KẾT NỐI THÀNH CÔNG VỚI {target_port}!")
                return True
            except Exception as e:
                print(f"[SERIAL ERROR] Không thể mở {target_port}: {e}. Thử lại sau 3s...")
                self.active_port = None
                time.sleep(3)
        return False

    def send_command(self, cmd):
        if self.ser and self.ser.is_open:
            try:
                msg = (cmd.strip() + "\n").encode('utf-8')
                self.ser.write(msg)
                self.ser.flush()
                print(f"[SERIAL TX] -> {cmd}")
                return True
            except Exception as e:
                print(f"[SERIAL TX ERROR] {e}")
        return False

    def read_loop(self):
        while self.running:
            if not self.ser or not self.ser.is_open:
                if not self.connect():
                    break

            try:
                line = self.ser.readline().decode('utf-8', errors='ignore').strip()
                if line:
                    now = datetime.now().strftime("%H:%M:%S")
                    print(f"[{now} ARDUINO] {line}")
                    self.process_arduino_message(line, now)
            except Exception as e:
                print(f"[SERIAL READ ERROR] {e}")
                if self.ser:
                    try:
                        self.ser.close()
                    except:
                        pass
                self.ser = None
                time.sleep(2)

    def process_arduino_message(self, line, now_time):
        if "[ACCESS GRANTED]" in line:
            source = line.replace("[ACCESS GRANTED]", "").strip()
            msg = (
                f"🎉 <b>[CỬA ĐÃ MỞ THÀNH CÔNG]</b>\n\n"
                f"🔑 <b>Phương thức:</b> <code>{source}</code>\n"
                f"⏰ <b>Thời gian:</b> {now_time}\n"
                f"⏱️ <i>Cửa sẽ tự động khóa lại sau 5 giây.</i>"
            )
            broadcast_message(msg)

        elif "[INFO] Auto-locking" in line:
            msg = f"🔒 <b>[ĐÃ KHÓA CỬA]</b>\nChốt khóa đã tự động đóng an toàn lúc {now_time}."
            broadcast_message(msg)

        elif "[WRONG PASSWORD]" in line:
            attempt_info = line.replace("[WRONG PASSWORD]", "").strip()
            msg = (
                f"⚠️ <b>[CẢNH BÁO BẢO MẬT]</b>\n\n"
                f"❌ Có người vừa nhập <b>SAI MẬT KHẨU</b> tại ổ khóa!\n"
                f"📌 <b>Chi tiết:</b> {attempt_info}\n"
                f"⏰ <b>Thời gian:</b> {now_time}"
            )
            broadcast_message(msg)

        elif "[LOCKOUT]" in line:
            msg = (
                f"🚨🚨 <b>[BÁO ĐỘNG ĐỎ - KHÓA HỆ THỐNG]</b>\n\n"
                f"Hệ thống đã phát hiện hành vi dò mật khẩu quá 5 lần!\n"
                f"🚫 <b>Toàn bộ bàn phím đã bị KHÓA 60 GIÂY</b> để ngăn chặn kẻ trộm!\n"
                f"⏰ <b>Thời gian:</b> {now_time}"
            )
            broadcast_message(msg)

        elif "[INVALID CARD]" in line:
            card_info = line.replace("[INVALID CARD]", "").strip()
            msg = (
                f"🚨 <b>[CẢNH BÁO BẢO MẬT - THẺ LẠ]</b>\n\n"
                f"Phát hiện có đối tượng vừa quẹt <b>THẺ TỪ KHÔNG HỢP LỆ</b> tại ổ khóa!\n"
                f"📌 <b>Chi tiết:</b> <code>{card_info}</code>\n"
                f"⏰ <b>Thời gian:</b> {now_time}"
            )
            broadcast_message(msg)

        elif "[WARNING] Button is stuck" in line:
            msg = (
                f"⚠️ <b>[CẢNH BÁO PHẦN CỨNG]</b>\n"
                f"Nút bấm cơ bên trong đang bị kẹt hoặc chập chân trên bo mạch lúc {now_time}."
            )
            broadcast_message(msg)

        elif "[EEPROM] New Password Saved" in line:
            msg = (
                f"🔑 <b>[THÔNG BÁO HỆ THỐNG]</b>\n"
                f"Mật khẩu mở cửa vừa được <b>THAY ĐỔI THÀNH CÔNG</b> và lưu vào bộ nhớ EEPROM lúc {now_time}."
            )
            broadcast_message(msg)

        elif "[EEPROM] New Auto-lock Duration Saved" in line:
            duration_info = line.split(":")[-1].strip()
            msg = (
                f"⏱️ <b>[THÔNG BÁO HỆ THỐNG]</b>\n"
                f"Thời gian tự động đóng cửa vừa được <b>CẬP NHẬT THÀNH {duration_info}</b> lúc {now_time}."
            )
            broadcast_message(msg)

bridge = SerialBridge(DEFAULT_COM_PORT, BAUD_RATE)

def handle_telegram_updates():
    offset = 0
    print("[TELEGRAM] Đang lắng nghe tin nhắn từ Telegram...")
    while True:
        try:
            url = f"{BASE_URL}/getUpdates"
            params = {"offset": offset, "timeout": 20}
            resp = requests.get(url, params=params, timeout=25)
            if resp.status_code != 200:
                time.sleep(2)
                continue

            data = resp.json()
            if not data.get("ok"):
                time.sleep(2)
                continue

            for update in data.get("result", []):
                offset = update["update_id"] + 1

                # 1. Xử lý tin nhắn văn bản
                if "message" in update:
                    msg = update["message"]
                    chat_id = msg["chat"]["id"]
                    text = msg.get("text", "").strip()
                    user_name = msg["from"].get("first_name", "Chủ nhà")

                    if chat_id not in registered_chats:
                        registered_chats.add(chat_id)
                        save_chats()
                        print(f"[NEW USER] Đã đăng ký nhận thông báo cho chat_id: {chat_id}")

                    t_lower = text.lower()

                    if t_lower in ["/start", "start", "/menu", "menu", "/help", "help", "hi", "hello"]:
                        welcome_text = (
                            f"Xin chào <b>{user_name}</b>! 👋\n\n"
                            f"🎮 <b>BẢNG ĐIỀU KHIỂN Ổ KHÓA IOT</b>\n"
                            f"Bạn hãy chạm trực tiếp vào các nút bên dưới để điều khiển:"
                        )
                        send_telegram_message(chat_id, welcome_text, get_main_keyboard())

                    elif t_lower in ["/unlock", "unlock", "/open", "open", "mở cửa", "mo cua"]:
                        bridge.send_command("UNLOCK")
                        send_telegram_message(chat_id, "⚡ <b>Đang gửi lệnh MỞ CỬA tới ổ khóa...</b>", get_main_keyboard())

                    elif t_lower in ["/status", "status", "trạng thái", "trang thai"]:
                        bridge.send_command("STATUS")
                        port_label = bridge.active_port or "Đang chờ USB..."
                        status_text = (
                            f"📊 <b>TRẠNG THÁI HỆ THỐNG SMART LOCK</b>\n\n"
                            f"• <b>Kết nối:</b> Online ({port_label} - {BAUD_RATE} baud)\n"
                            f"• <b>Trạng thái:</b> Sẵn sàng nhận lệnh\n"
                            f"• <b>Thời gian hiện tại:</b> {datetime.now().strftime('%H:%M:%S - %d/%m/%Y')}"
                        )
                        send_telegram_message(chat_id, status_text, get_main_keyboard())

                    else:
                        # Tin nhắn bất kỳ cũng gửi lại bảng điều khiển
                        reply_text = (
                            f"🎮 <b>BẢNG ĐIỀU KHIỂN Ổ KHÓA IOT</b>\n"
                            f"Chạm vào các nút bên dưới để thao tác:"
                        )
                        send_telegram_message(chat_id, reply_text, get_main_keyboard())

                # 2. Xử lý nút bấm tương tác (Inline Buttons)
                elif "callback_query" in update:
                    cb = update["callback_query"]
                    cb_id = cb["id"]
                    chat_id = cb["message"]["chat"]["id"]
                    cb_data = cb.get("data", "")

                    if cb_data == "cmd_unlock":
                        answer_callback_query(cb_id, "Đang mở cửa...")
                        bridge.send_command("UNLOCK")
                        send_telegram_message(chat_id, "⚡ <b>Đang gửi lệnh MỞ CỬA từ xa tới ổ khóa...</b>")

                    elif cb_data == "cmd_status":
                        answer_callback_query(cb_id)
                        port_label = bridge.active_port or "Đang chờ USB..."
                        status_text = (
                            f"📊 <b>TRẠNG THÁI HỆ THỐNG SMART LOCK</b>\n\n"
                            f"• <b>Kết nối:</b> Online ({port_label})\n"
                            f"• <b>Nền tảng:</b> Arduino Nano ATmega328P\n"
                            f"• <b>Trạng thái:</b> Sẵn sàng nhận lệnh\n"
                            f"• <b>Thời gian:</b> {datetime.now().strftime('%H:%M:%S')}"
                        )
                        send_telegram_message(chat_id, status_text, get_main_keyboard())

                    elif cb_data == "cmd_help":
                        answer_callback_query(cb_id)
                        help_text = (
                            f"📖 <b>HƯỚNG DẪN:</b>\n"
                            f"Bấm <b>[🔓 MỞ CỬA TỪ XA]</b> để xoay chốt khóa mở cửa.\n"
                            f"Cửa sẽ tự động đóng và khóa lại sau 5 giây."
                        )
                        send_telegram_message(chat_id, help_text, get_main_keyboard())

        except Exception as e:
            print(f"[TELEGRAM POLLING ERROR] {e}")
            time.sleep(3)

def main():
    load_chats()
    set_bot_commands()
    print("==================================================")
    print("    IOT SMART LOCK - TELEGRAM GATEWAY RUNNING    ")
    print(f"    Bot: @My_Smart_Lock2341_Bot                  ")
    print(f"    Serial: Auto-detect @ {BAUD_RATE} bps        ")
    print("==================================================")

    serial_thread = threading.Thread(target=bridge.read_loop, daemon=True)
    serial_thread.start()

    handle_telegram_updates()

if __name__ == "__main__":
    main()
