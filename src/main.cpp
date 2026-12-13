/**
 * ====================================================================
 * PROJECT: HỆ THỐNG Ổ KHÓA THÔNG MINH IOT HOÀN CHỈNH (SMART LOCK IOT)
 * Nền tảng: Arduino Nano ATmega328P (Hardware)
 * ====================================================================
 * PHƯƠNG THỨC MỞ KHÓA & BẢO MẬT:
 *  1. Quẹt Thẻ từ RFID-RC522 (Thẻ trắng Admin: F7 86 28 06, Thẻ xanh: 01 87 24 07)
 *  2. Nhập Mật khẩu Keypad 4x4 (Mặc định: 123456, lưu EEPROM vĩnh viễn)
 *  3. Nút bấm cơ học mở cửa từ bên trong (Inside Button A0)
 *  4. Điều khiển từ xa qua 4G/Internet với Telegram Bot
 *  5. Menu 'A': Đổi mật khẩu chủ động lưu vào EEPROM
 *  6. Menu 'B': Cài đặt thời gian tự động khóa (2 - 30 giây) lưu EEPROM
 *  7. Báo động chống trộm: Khóa 60s khi nhập sai quá 5 lần (Pass hoặc Thẻ lạ)
 * ====================================================================
 */

#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <Keypad.h>
#include <Servo.h>
#include <SPI.h>
#include <MFRC522.h>
#include <EEPROM.h>

// --- CẤU HÌNH NGOẠI VI ---
const int PIN_SERVO     = A1;
const int PIN_BUZZER    = A2;
const int PIN_LED_GREEN = A3;
const int PIN_BUTTON    = A0;
const int PIN_RFID_SS   = 10;

// Khai báo RFID với chân RST cắm nguồn 3.3V
MFRC522 mfrc522(PIN_RFID_SS, MFRC522::UNUSED_PIN);

// --- ĐỊA CHỈ BỘ NHỚ EEPROM ---
const int EEPROM_MAGIC_ADDR = 0;
const byte EEPROM_MAGIC_VAL = 0x5C;
const int EEPROM_PASS_ADDR  = 1;    // 10 byte cho mật khẩu (tối đa 8 ký tự + null)
const int EEPROM_TIME_ADDR  = 15;   // 1 byte lưu thời gian tự khóa (giây)

// --- CẤU HÌNH LCD I2C ---
LiquidCrystal_I2C lcd(0x27, 16, 2);

// --- CẤU HÌNH KEYPAD 4x4 (ĐÃ CÂN CHỈNH KHỚP PHẦN CỨNG 100%) ---
const byte ROWS = 4;
const byte COLS = 4;

char keys[ROWS][COLS] = {
  {'1', '2', '3', 'A'},
  {'4', '5', '6', 'B'},
  {'7', '8', '9', 'C'},
  {'*', '0', '#', 'D'}
};

byte rowPins[ROWS] = {2, 3, 4, 5};
byte colPins[COLS] = {7, 6, 8, 9}; // Đảo D7 và D6 để khớp 100% ma trận

Keypad keypad = Keypad(makeKeymap(keys), rowPins, colPins, ROWS, COLS);
Servo lockServo;

// --- DANH SÁCH THẺ TỪ ĐƯỢC PHÉP TRUY CẬP (WHITELIST) ---
const byte NUM_AUTH_CARDS = 2;
const String AUTH_CARDS[NUM_AUTH_CARDS] = {
  "F7 86 28 06", // Thẻ trắng (Chủ nhà / Admin)
  "01 87 24 07"  // Móc khóa xanh (Thành viên)
};
const char* CARD_NAMES[NUM_AUTH_CARDS] = {
  "THE TRANG (ADMIN)",
  "THE XANH (KEYFOB)"
};

// --- THÔNG SỐ HỆ THỐNG ---
String correctPassword = "123456";
int autoLockSeconds    = 5;
String inputPassword   = "";
int failedAttempts     = 0;
const int MAX_FAILED_ATTEMPTS = 5;
const unsigned long LOCKOUT_DURATION_MS = 60000;

const int SERVO_POS_LOCKED   = 0;
const int SERVO_POS_UNLOCKED = 90;

// --- NGUYÊN MẪU HÀM ---
void showHomeScreen();
void unlockDoor(const char* message);
void triggerWrongPassword();
void triggerInvalidCard(const String& uid);
void handleSystemLockout();
void beep(int frequency, int duration);
void loadSettingsFromEEPROM();
void savePasswordToEEPROM(const String& newPass);
void saveDurationToEEPROM(int newDuration);
String readKeypadString(int maxLen, bool mask, unsigned long timeoutMs = 15000);
void menuChangePassword();
void menuChangeDuration();
void checkRFID();

void setup() {
  Serial.begin(9600);
  Serial.println(F("\n=== SMART LOCK SYSTEM INITIALIZING ==="));

  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_LED_GREEN, OUTPUT);
  pinMode(PIN_BUTTON, INPUT_PULLUP);

  digitalWrite(PIN_BUZZER, LOW);
  digitalWrite(PIN_LED_GREEN, LOW);

  lockServo.attach(PIN_SERVO);
  lockServo.write(SERVO_POS_LOCKED);

  lcd.init();
  lcd.backlight();

  // Khởi động SPI & Module RFID
  SPI.begin();
  mfrc522.PCD_Init();

  // Đọc cài đặt lưu trong EEPROM
  loadSettingsFromEEPROM();

  lcd.setCursor(3, 0);
  lcd.print("SMART LOCK");
  lcd.setCursor(1, 1);
  lcd.print("SYSTEM READY!");
  
  // Test nhấp nháy LED & Còi khi khởi động
  digitalWrite(PIN_LED_GREEN, HIGH);
  beep(1200, 150);
  digitalWrite(PIN_LED_GREEN, LOW);
  delay(150);
  digitalWrite(PIN_LED_GREEN, HIGH);
  delay(150);
  digitalWrite(PIN_LED_GREEN, LOW);
  delay(800);

  showHomeScreen();
}

void loop() {
  // 1. Kiểm tra quét thẻ từ RFID
  checkRFID();

  // 2. Kiểm tra nút bấm cơ mở cửa từ bên trong
  if (digitalRead(PIN_BUTTON) == LOW) {
    delay(50); // Chống rung phím
    if (digitalRead(PIN_BUTTON) == LOW) {
      unlockDoor("INSIDE BUTTON");
      return;
    }
  }

  // 3. Quét phím bấm từ Keypad
  char key = keypad.getKey();
  if (key) {
    beep(1800, 25);
    Serial.print(F("Key: "));
    Serial.println(key);

    if (key == '*') {
      if (inputPassword.length() == 0) return;

      if (inputPassword == correctPassword) {
        unlockDoor("PASSWORD CORRECT");
      } else {
        triggerWrongPassword();
      }
      inputPassword = "";
    } 
    else if (key == '#') {
      inputPassword = "";
      showHomeScreen();
    } 
    else if (key == 'A') {
      menuChangePassword();
      inputPassword = "";
    }
    else if (key == 'B') {
      menuChangeDuration();
      inputPassword = "";
    }
    else if (key >= '0' && key <= '9') {
      if (inputPassword.length() < 8) {
        inputPassword += key;
        lcd.setCursor(0, 1);
        lcd.print("Pass: ");
        for (unsigned int i = 0; i < inputPassword.length(); i++) {
          lcd.print('*');
        }
        for (int i = inputPassword.length(); i < 8; i++) {
          lcd.print(' ');
        }
      }
    } 
    else if (key == 'C') {
      inputPassword = "";
      showHomeScreen();
    }
  }

  // 4. Kiểm tra lệnh điều khiển từ xa qua cổng Serial (IoT Telegram Gateway)
  if (Serial.available() > 0) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    if (cmd.equalsIgnoreCase("UNLOCK") || cmd.equalsIgnoreCase("OPEN")) {
      unlockDoor("TELEGRAM IOT");
    } else if (cmd.equalsIgnoreCase("STATUS")) {
      Serial.print(F("[STATUS] ONLINE | PASS_LEN="));
      Serial.print(correctPassword.length());
      Serial.print(F(" | AUTO_LOCK="));
      Serial.print(autoLockSeconds);
      Serial.println(F("s"));
    }
  }
}

// ================================================================
// XỬ LÝ QUÉT THẺ TỪ RFID
// ================================================================
void checkRFID() {
  if (!mfrc522.PICC_IsNewCardPresent()) return;
  if (!mfrc522.PICC_ReadCardSerial()) return;

  // Đọc mã UID dạng chuỗi Hex
  String uidStr = "";
  for (byte i = 0; i < mfrc522.uid.size; i++) {
    if (mfrc522.uid.uidByte[i] < 0x10) uidStr += "0";
    uidStr += String(mfrc522.uid.uidByte[i], HEX);
    if (i < mfrc522.uid.size - 1) uidStr += " ";
  }
  uidStr.toUpperCase();

  // So khớp với danh sách thẻ hợp lệ
  int matchedIndex = -1;
  for (int i = 0; i < NUM_AUTH_CARDS; i++) {
    if (uidStr == AUTH_CARDS[i]) {
      matchedIndex = i;
      break;
    }
  }

  if (matchedIndex >= 0) {
    // Thẻ hợp lệ -> Mở cửa
    unlockDoor(CARD_NAMES[matchedIndex]);
  } else {
    // Thẻ lạ / không hợp lệ
    triggerInvalidCard(uidStr);
  }

  mfrc522.PICC_HaltA();
  mfrc522.PCD_StopCrypto1();
}

void showHomeScreen() {
  lcd.clear();
  lcd.setCursor(3, 0);
  lcd.print("SMART LOCK");
  lcd.setCursor(0, 1);
  lcd.print("Enter Pass/Card:");
}

void unlockDoor(const char* message) {
  Serial.print(F("[ACCESS GRANTED] "));
  Serial.println(message);
  failedAttempts = 0;

  lcd.clear();
  lcd.setCursor(1, 0);
  lcd.print("DOOR UNLOCKED!");

  digitalWrite(PIN_LED_GREEN, HIGH);
  lockServo.write(SERVO_POS_UNLOCKED);

  // Âm thanh chào mừng vui vẻ
  beep(1000, 100);
  delay(50);
  beep(1500, 200);

  // Đếm ngược thời gian mở cửa
  for (int countdown = autoLockSeconds; countdown > 0; countdown--) {
    lcd.setCursor(1, 1);
    lcd.print("Auto lock: ");
    lcd.print(countdown);
    lcd.print("s   ");
    delay(1000);
  }

  // Tự động đóng chốt lại
  Serial.println(F("[INFO] Auto-locking..."));
  lockServo.write(SERVO_POS_LOCKED);
  digitalWrite(PIN_LED_GREEN, LOW);

  lcd.clear();
  lcd.setCursor(2, 0);
  lcd.print("DOOR LOCKED");
  delay(1000);

  // Kiểm tra nếu nút bấm cơ vẫn bị dính/chập
  if (digitalRead(PIN_BUTTON) == LOW) {
    lcd.clear();
    lcd.setCursor(1, 0);
    lcd.print("BUTTON STUCK!");
    lcd.setCursor(0, 1);
    lcd.print("Release button..");
    Serial.println(F("[WARNING] Button is stuck or shorted to GND!"));
    while (digitalRead(PIN_BUTTON) == LOW) {
      delay(100);
    }
    delay(200);
  }

  showHomeScreen();
}

void triggerWrongPassword() {
  failedAttempts++;
  Serial.print(F("[WRONG PASSWORD] Attempt: "));
  Serial.print(failedAttempts);
  Serial.print(F("/"));
  Serial.println(MAX_FAILED_ATTEMPTS);

  lcd.clear();
  lcd.setCursor(1, 0);
  lcd.print("WRONG PASSWORD!");
  lcd.setCursor(2, 1);
  lcd.print("Attempt: ");
  lcd.print(failedAttempts);
  lcd.print("/");
  lcd.print(MAX_FAILED_ATTEMPTS);

  for (int i = 0; i < 3; i++) {
    beep(400, 150);
    delay(100);
  }

  if (failedAttempts >= MAX_FAILED_ATTEMPTS) {
    handleSystemLockout();
  } else {
    delay(1000);
    showHomeScreen();
  }
}

void triggerInvalidCard(const String& uid) {
  failedAttempts++;
  Serial.print(F("[INVALID CARD] UID: "));
  Serial.print(uid);
  Serial.print(F(" | Attempt: "));
  Serial.print(failedAttempts);
  Serial.print(F("/"));
  Serial.println(MAX_FAILED_ATTEMPTS);

  lcd.clear();
  lcd.setCursor(1, 0);
  lcd.print("INVALID CARD!");
  lcd.setCursor(0, 1);
  lcd.print("UID: ");
  lcd.print(uid.substring(0, 11));

  for (int i = 0; i < 3; i++) {
    beep(400, 150);
    delay(100);
  }

  if (failedAttempts >= MAX_FAILED_ATTEMPTS) {
    handleSystemLockout();
  } else {
    delay(1500);
    showHomeScreen();
  }
}

void handleSystemLockout() {
  Serial.println(F("[LOCKOUT] System Locked for 60s!"));

  lcd.clear();
  lcd.setCursor(1, 0);
  lcd.print("SYSTEM LOCKED!");

  unsigned long startTime = millis();
  while (millis() - startTime < LOCKOUT_DURATION_MS) {
    unsigned long remainingSec = (LOCKOUT_DURATION_MS - (millis() - startTime)) / 1000;
    lcd.setCursor(0, 1);
    lcd.print("Wait: ");
    lcd.print(remainingSec);
    lcd.print(" sec   ");

    beep(800, 50);
    delay(950);
  }

  failedAttempts = 0;
  showHomeScreen();
}

void beep(int frequency, int duration) {
  tone(PIN_BUZZER, frequency, duration);
  delay(duration);
  noTone(PIN_BUZZER);
}

// ================================================================
// QUẢN LÝ BỘ NHỚ EEPROM & CÀI ĐẶT
// ================================================================
void loadSettingsFromEEPROM() {
  if (EEPROM.read(EEPROM_MAGIC_ADDR) != EEPROM_MAGIC_VAL) {
    Serial.println(F("[EEPROM] Initializing default settings..."));
    EEPROM.write(EEPROM_MAGIC_ADDR, EEPROM_MAGIC_VAL);
    savePasswordToEEPROM("123456");
    saveDurationToEEPROM(5);
  } else {
    char passBuf[10];
    for (int i = 0; i < 9; i++) {
      passBuf[i] = (char)EEPROM.read(EEPROM_PASS_ADDR + i);
    }
    passBuf[9] = '\0';
    correctPassword = String(passBuf);
    if (correctPassword.length() < 4 || correctPassword.length() > 8) {
      correctPassword = "123456";
      savePasswordToEEPROM("123456");
    }

    autoLockSeconds = EEPROM.read(EEPROM_TIME_ADDR);
    if (autoLockSeconds < 2 || autoLockSeconds > 30) {
      autoLockSeconds = 5;
      EEPROM.write(EEPROM_TIME_ADDR, 5);
    }
  }

  Serial.print(F("[EEPROM] Loaded Pass: "));
  Serial.print(correctPassword);
  Serial.print(F(" | Auto-Lock: "));
  Serial.print(autoLockSeconds);
  Serial.println(F("s"));
}

void savePasswordToEEPROM(const String& newPass) {
  for (unsigned int i = 0; i < 9; i++) {
    if (i < newPass.length()) {
      EEPROM.write(EEPROM_PASS_ADDR + i, newPass[i]);
    } else {
      EEPROM.write(EEPROM_PASS_ADDR + i, '\0');
    }
  }
  correctPassword = newPass;
  Serial.print(F("[EEPROM] New Password Saved: "));
  Serial.println(newPass);
}

void saveDurationToEEPROM(int newDuration) {
  autoLockSeconds = newDuration;
  EEPROM.write(EEPROM_TIME_ADDR, (byte)newDuration);
  Serial.print(F("[EEPROM] New Auto-lock Duration Saved: "));
  Serial.print(newDuration);
  Serial.println(F("s"));
}

String readKeypadString(int maxLen, bool mask, unsigned long timeoutMs) {
  String res = "";
  unsigned long lastAction = millis();
  while (millis() - lastAction < timeoutMs) {
    char k = keypad.getKey();
    if (k) {
      lastAction = millis();
      beep(1800, 25);
      if (k == '*') {
        return res;
      } else if (k == '#' || k == 'C') {
        return "";
      } else if (k >= '0' && k <= '9') {
        if (res.length() < (unsigned int)maxLen) {
          res += k;
          if (mask) {
            lcd.print('*');
          } else {
            lcd.print(k);
          }
        }
      }
    }
  }
  return "";
}

void menuChangePassword() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("CHANGE PASSWORD");
  lcd.setCursor(0, 1);
  lcd.print("Old Pass: ");

  String oldPass = readKeypadString(8, true);
  if (oldPass == "") {
    showHomeScreen();
    return;
  }

  if (oldPass != correctPassword) {
    lcd.clear();
    lcd.setCursor(1, 0);
    lcd.print("WRONG PASSWORD!");
    lcd.setCursor(2, 1);
    lcd.print("Action Denied");
    beep(400, 300);
    delay(1500);
    showHomeScreen();
    return;
  }

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("New Pass (4-8):");
  lcd.setCursor(0, 1);
  lcd.print("New: ");

  String newPass1 = readKeypadString(8, true);
  if (newPass1.length() < 4) {
    lcd.clear();
    lcd.setCursor(1, 0);
    lcd.print("TOO SHORT (<4)");
    lcd.setCursor(2, 1);
    lcd.print("Pass Cancelled");
    beep(400, 300);
    delay(1500);
    showHomeScreen();
    return;
  }

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Confirm New Pass");
  lcd.setCursor(0, 1);
  lcd.print("Conf: ");

  String newPass2 = readKeypadString(8, true);
  if (newPass1 == newPass2) {
    savePasswordToEEPROM(newPass1);
    lcd.clear();
    lcd.setCursor(1, 0);
    lcd.print("PASS CHANGED!");
    lcd.setCursor(2, 1);
    lcd.print("SAVED EEPROM");
    beep(1000, 100);
    delay(50);
    beep(1500, 200);
    delay(1500);
  } else {
    lcd.clear();
    lcd.setCursor(1, 0);
    lcd.print("NOT MATCHED!");
    lcd.setCursor(2, 1);
    lcd.print("Pass Unchanged");
    beep(400, 300);
    delay(1500);
  }

  showHomeScreen();
}

void menuChangeDuration() {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("AUTO-LOCK TIME");
  lcd.setCursor(0, 1);
  lcd.print("Now: ");
  lcd.print(autoLockSeconds);
  lcd.print("s New: ");

  String timeInput = readKeypadString(2, false);
  if (timeInput != "") {
    int newTime = timeInput.toInt();
    if (newTime >= 2 && newTime <= 30) {
      saveDurationToEEPROM(newTime);
      lcd.clear();
      lcd.setCursor(2, 0);
      lcd.print("TIME UPDATED!");
      lcd.setCursor(2, 1);
      lcd.print("Duration: ");
      lcd.print(newTime);
      lcd.print("s");
      beep(1200, 150);
      delay(1500);
    } else {
      lcd.clear();
      lcd.setCursor(1, 0);
      lcd.print("INVALID VALUE!");
      lcd.setCursor(1, 1);
      lcd.print("Range: 2 - 30s");
      beep(400, 300);
      delay(1500);
    }
  }

  showHomeScreen();
}
