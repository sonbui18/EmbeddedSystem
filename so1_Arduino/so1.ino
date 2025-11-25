#include <Keypad.h>
#include <LiquidCrystal_I2C.h>
#include <Servo.h>
#include <EEPROM.h>
#include <Wire.h>
#include <SoftwareSerial.h>

#define I2C_ADDR    0x27
#define LCD_COLUMNS 16
#define LCD_LINES   2

#define TX_PIN A0
#define RX_PIN A1

SoftwareSerial espSerial(RX_PIN, TX_PIN); // RX, TX
LiquidCrystal_I2C lcd(I2C_ADDR, LCD_COLUMNS, LCD_LINES);
// Loại bỏ đối tượng RTC

const uint8_t ROWS = 4;
const uint8_t COLS = 4;
char keys[ROWS][COLS] = {
  { '1', '2', '3', 'A' },
  { '4', '5', '6', 'B' },
  { '7', '8', '9', 'C' },
  { '*', '0', '#', 'D' }
};
uint8_t colPins[COLS] = { 5, 4, 3, 2 };
uint8_t rowPins[ROWS] = { 9, 8, 7, 6 };
Keypad keypad = Keypad(makeKeymap(keys), rowPins, colPins, ROWS, COLS);

// Giảm kích thước của các mảng ký tự
char passwordBuffer[8] = "1234"; // Thay String bằng mảng char
char inputBuffer[10] = "";       // Giảm kích thước buffer
char tempBuffer[10] = "";        // Buffer tạm thời
char newPassBuffer[10] = "";     // Buffer mật khẩu mới
int inputLength = 0;
int tempLength = 0;
int newPassLength = 0;
int failedAttempts = 0;
const int maxAttempts = 3;

// Biến cho trạng thái khóa
bool isLocked = false;
unsigned long lockStartTime = 0;
unsigned long lockDuration = 30000;
int failLockCount = 0;

// Biến cho servo và nút
Servo doorServo;
const int servoPin = 10;
const int buttonPin = 11;
const int closeButtonPin = 12;
bool doorOpen = false;
bool closeButtonPressed = false;
unsigned long closeButtonPressTime = 0;

// Biến cho LED cảnh báo
const int ledAlarmPin = 13;
unsigned long doorOpenTime = 0;
const unsigned long warnDelay = 15000;
bool isWarning = false;
unsigned long lastBlinkTime = 0;
const unsigned long blinkInterval = 300;
bool ledState = false;

// Định nghĩa EEPROM
#define EEPROM_PASSWORD_VALID_ADDR 0
#define EEPROM_PASSWORD_LENGTH_ADDR 1
#define EEPROM_PASSWORD_START_ADDR 2
#define EEPROM_VALID_FLAG 0xAA
#define DEFAULT_PASSWORD "1234"

// Lưu mật khẩu master trong bộ nhớ flash thay vì RAM
const char MASTER_PASS[] PROGMEM = "13579";

// Biến cho thời gian - thay đổi sang biến đơn giản
unsigned long lastTimeUpdate = 0;
unsigned long lastActivityTime = 0;
unsigned long lastTimeI2CSend = 0;
bool isLCDBacklightOn = true;

// Biến cho chức năng cài đặt thời gian - đơn giản hóa
bool isInSettingMode = false;
byte settingStep = 0;

// Thêm biến đếm số lần nhập sai mật khẩu khi đổi mật khẩu
int failedChangeAttempts = 0;
const int maxChangeAttempts = 3; // Số lần tối đa được nhập sai khi đổi mật khẩu

void setup() {
  // Khởi tạo cơ bản
  Serial.begin(9600);
  espSerial.begin(9600);
  lcd.init();
  lcd.backlight();
  
  // Khởi tạo EEPROM
  //EEPROM.begin(512);
  
  // Đọc mật khẩu từ EEPROM
  loadPasswordFromEEPROM();
  
  // Thiết lập các pin
  pinMode(servoPin, OUTPUT);
  pinMode(buttonPin, INPUT_PULLUP);
  pinMode(closeButtonPin, INPUT_PULLUP);
  pinMode(ledAlarmPin, OUTPUT);
  digitalWrite(ledAlarmPin, LOW);
  
  // Khởi tạo I2C
  Wire.begin();
  
  // Hiển thị thông báo khởi động đơn giản
  // lcd.clear();
  // lcd.print(F("Khoi dong..."));
  // delay(1000);
  // lcd.clear();
  // lcd.print(F("Nhap mat khau:"));

  stServo();
}

void loop() {
  // Kiểm tra chế độ cài đặt thời gian
  if (isInSettingMode) {
    char key = keypad.getKey();
    if (key == 'B') {
      // Hủy chế độ cài đặt thời gian
      isInSettingMode = false;
      clearInput();
    }
    return;
  }
  
  // Xử lý trạng thái khóa
  if (isLocked) {
    handleLockedState();
  } else {
    // Xử lý phím nhấn khi không bị khóa
    char key = keypad.getKey();
    if (key) {
      wakeLCD();
      handleKeyPress(key);
    }
    
    // Xử lý nút nhấn mở cửa
    if (digitalRead(buttonPin) == LOW && !doorOpen) {
      openDoor();
      delay(500); // Giảm thời gian delay
    }
    
    // Xử lý nút nhấn đóng cửa và cảnh báo
    handleCloseButton();
    handleDoorAlarm();
  }
  
  // Tiết kiệm điện LCD
  handleLCDPowerSaving();
  
  // Gửi dữ liệu thông thường mỗi 1 giây
  static unsigned long lastSendTime = 0;
  if (millis() - lastSendTime >= 1000) { // Mỗi 1 giây
    lastSendTime = millis();
    sendSimpleDataToESP();
  }

  // Kiểm tra lệnh từ xa thông qua ESP8266
  if (espSerial.available() > 0) {
    String command = espSerial.readStringUntil('\n');
    
    if (command.startsWith("REMOTE:OPEN")) {
      // Xử lý lệnh mở cửa từ xa
      if (!doorOpen) {
        lcd.clear();
        lcd.print("Lenh mo cua");
        lcd.setCursor(0, 1);
        lcd.print("tu ung dung!");
        delay(1000);
        openDoor();
      }
    } 
    else if (command.startsWith("REMOTE:CLOSE")) {
      // Xử lý lệnh đóng cửa từ xa
      if (doorOpen) {
        lcd.clear();
        lcd.print("Lenh dong cua");
        lcd.setCursor(0, 1);
        lcd.print("tu ung dung!");
        delay(1000);
        closeDoor();
      }
    }
  }
}

/**
 * Gửi dữ liệu đơn giản qua UART đến ESP8266
 */
void sendSimpleDataToESP() {
  // Chỉ gửi thời gian hoạt động nếu cửa đóng, để tránh spam khi có sự kiện quan trọng
  if (!doorOpen) {
    // Gửi timestamp trạng thái hệ thống
    unsigned long runTime = millis() / 1000; // Thời gian chạy tính bằng giây
    
    espSerial.print("STATUS:");
    espSerial.print(runTime);
    espSerial.println();
  }
}

/**
 * Xử lý trạng thái khi hệ thống bị khóa
 */
void handleLockedState() {
  if (isLocked) {
    unsigned long elapsedTime = millis() - lockStartTime;
    if (elapsedTime >= lockDuration) {
      // Hết thời gian khóa
      isLocked = false;
      clearInput();
    } else {
      // Hiển thị thời gian còn lại
      lcd.setCursor(0, 0);
      lcd.print("He thong bi khoa");
      lcd.setCursor(0, 1);
      int secondsLeft = (lockDuration - elapsedTime) / 1000;
      lcd.print("Cho ");
      lcd.print(secondsLeft);
      lcd.print(" giay    ");
    }
  }
}

/**
 * Kích hoạt khóa hệ thống sau khi nhập sai nhiều lần
 */
void activateLock() {
  // Tăng số lần khóa và tính toán thời gian khóa
  failLockCount++;
  
  // Tính thời gian khóa dựa trên số lần đã khóa
  if (failLockCount == 1) {
    lockDuration = 30000; // 30 giây cho lần đầu
  } else if (failLockCount == 2) {
    lockDuration = 60000; // 1 phút cho lần thứ 2
  } else if (failLockCount == 3) {
    lockDuration = 120000; // 2 phút cho lần thứ 3
  } else {
    lockDuration = 300000; // 5 phút cho các lần tiếp theo
  }
  
  // Hiển thị thông báo khóa
  lcd.clear();
  lcd.print("Khoa tam thoi!");
  
  // Hiển thị thời gian khóa
  displayLockDuration();
  
  // Hiển thị thông báo khóa 2 giây trước khi bắt đầu tính thời gian
  delay(2000);
  
  // Sau khi hiển thị xong mới bắt đầu khóa
  isLocked = true;
  lockStartTime = millis();
}

/**
 * Hiển thị thời gian khóa lên LCD
 */
void displayLockDuration() {
  lcd.setCursor(0, 1);
  if (lockDuration >= 60000) {
    // Hiển thị dạng phút
    int minutes = lockDuration / 60000;
    int seconds = (lockDuration % 60000) / 1000;
    lcd.print(minutes);
    lcd.print(" phut");
    if (seconds > 0) {
      lcd.print(" ");
      lcd.print(seconds);
      lcd.print("s");
    }
  } else {
    // Hiển thị dạng giây
    lcd.print(lockDuration / 1000);
    lcd.print(" giay");
  }
}

// Hiển thị thông báo trên LCD
void displayMessage(const char* message, int line, int delayMs) {
  lcd.setCursor(0, line);
  
  // Đo độ dài của chuỗi
  int msgLen = strlen(message);
  
  if (msgLen <= LCD_COLUMNS) {
    lcd.print(message);
    
    // Xóa phần còn lại của dòng
    for (int i = msgLen; i < LCD_COLUMNS; i++) {
      lcd.print(' ');
    }
    
    if (delayMs > 0) delay(delayMs);
  } else {
    // Xử lý thông báo dài
    for (int i = 0; i < msgLen - LCD_COLUMNS + 1; i++) {
      lcd.setCursor(0, line);
      lcd.print(message + i);
      delay(500);
    }
  }
}

/**
 * Xử lý phím nhấn từ keypad
 */
void handleKeyPress(char key) {
  updateActivityTime(); // Cập nhật thời gian hoạt động
  Serial.println(key);
  
  // Xử lý tổ hợp phím khôi phục mật khẩu (*0#)
  static int resetSequence = 0;
  if (key == '*' && resetSequence == 0) resetSequence = 1;
  else if (key == '0' && resetSequence == 1) resetSequence = 2;
  else if (key == '#' && resetSequence == 2) {
    resetPassword();
    resetSequence = 0;
    return;
  } else {
    resetSequence = 0;
  }
  
  // Thêm tổ hợp phím để vào chế độ cài đặt thời gian (*1#)
  // static int timeSettingSequence = 0;
  // if (key == '*' && timeSettingSequence == 0) timeSettingSequence = 1;
  // else if (key == '1' && timeSettingSequence == 1) timeSettingSequence = 2;
  // else if (key == '#' && timeSettingSequence == 2) {
  //   startTimeSettingMode();
  //   timeSettingSequence = 0;
  //   return;
  // } else {
  //   timeSettingSequence = 0;
  // }

  // Thêm tổ hợp phím để cập nhật thời gian từ máy tính (*2#)
  // static int timeUpdateSequence = 0;
  // if (key == '*' && timeUpdateSequence == 0) timeUpdateSequence = 1;
  // else if (key == '2' && timeUpdateSequence == 1) timeUpdateSequence = 2;
  // else if (key == '#' && timeUpdateSequence == 2) {
  //   updateRTCFromCompileTime();
  //   timeUpdateSequence = 0;
  //   return;
  // } else {
  //   timeUpdateSequence = 0;
  // }
  
  // Xử lý các phím nhấn thông thường
  if (!doorOpen) {
    if (key == '#') {
      checkPassword();
    } else if (key == 'D') {
      clearInput();
    } else if (inputLength < sizeof(inputBuffer) - 1) {
      // Thêm ký tự vào buffer
      inputBuffer[inputLength++] = key;
      lcd.setCursor(inputLength - 1, 1);
      lcd.print('*');
    }
  }
  
  if (key == 'A') {
    initiatePasswordChange();
  }
}

/**
 * Xử lý nút nhấn đóng cửa
 */
void handleCloseButton() {
  if (digitalRead(closeButtonPin) == LOW && doorOpen) {
    updateActivityTime(); // Cập nhật thời gian hoạt động
    // Nút đang được nhấn
    if (!closeButtonPressed) {
      // Mới bắt đầu nhấn
      closeButtonPressed = true;
      closeButtonPressTime = millis();
    } else {
      // Đã nhấn và đang giữ
      if (millis() - closeButtonPressTime >= 1500) {
        // Đã nhấn đủ 1,5 giây
        closeDoor();
        closeButtonPressed = false; // Reset trạng thái
      }
    }
  } else {
    // Nút không được nhấn hoặc đã buông ra
    closeButtonPressed = false;
  }
}

/**
 * Kiểm tra mật khẩu nhập vào
 */
void checkPassword() {
  bool isCorrect = true;
  
  // So sánh với mật khẩu lưu trữ
  if (inputLength != strlen(passwordBuffer)) {
    isCorrect = false;
  } else {
    for (int i = 0; i < inputLength; i++) {
      if (inputBuffer[i] != passwordBuffer[i]) {
        isCorrect = false;
        break;
      }
    }
  }
  
  // Kiểm tra với mật khẩu chính
  bool isMaster = true;
  if (inputLength != 5) { // Độ dài của "13579"
    isMaster = false;
  } else {
    for (int i = 0; i < 5; i++) {
      if (inputBuffer[i] != pgm_read_byte(&MASTER_PASS[i])) {
        isMaster = false;
        break;
      }
    }
  }
  
  if (isCorrect || isMaster) {
    lcd.clear();
    lcd.print(F("Mo cua thanh cong!"));
    delay(1000);
    openDoor();
    failedAttempts = 0;
    delay(1500);
  } else {
    failedAttempts++;
    lcd.clear();
    // Hiển thị thông báo sai mật khẩu
    if (failedAttempts >= maxAttempts || failedAttempts >= 3) {
      activateLock(); // Kích hoạt khóa hệ thống
    } else {
      // Hiển thị thông báo sai mật khẩu
      lcd.print("Sai mat khau!");
      lcd.setCursor(0, 1);
      lcd.print("Con ");
      lcd.print(maxAttempts - failedAttempts);
      lcd.print(" lan thu");
      delay(2000);
    }
  }
  
  if(!doorOpen && !isLocked) clearInput();
}

/**
 * Khởi tạo quá trình đổi mật khẩu
 */
void initiatePasswordChange() {
  lcd.clear();
  displayMessage("Nhap mat khau cu:", 0, 0);
  lcd.setCursor(0, 1);
  //lcd.print("B: Huy"); // Thêm hướng dẫn hủy
  tempLength = 0;
  memset(tempBuffer, 0, sizeof(tempBuffer));

  while (true) {
    char key = keypad.getKey();
    Serial.println(key);
    if (key) {
      if (key == 'B') {
        // Thêm chức năng hủy khi nhấn phím B
        lcd.clear();
        lcd.print("Da huy doi MK!");
        delay(1500);
        clearInput();
        return;
      } else if (key == '#') break;
      else if (key == 'D' && tempLength > 0) {
        tempBuffer[--tempLength] = '\0';
        lcd.setCursor(tempLength, 1);
        lcd.print(' ');
        lcd.setCursor(tempLength, 1);
      } else if (key != 'D' && tempLength < sizeof(tempBuffer) - 1) {
        tempBuffer[tempLength++] = key;
        lcd.setCursor(tempLength - 1, 1);
        lcd.print('*');
      }
    }
  }

  if (strcmp(tempBuffer, passwordBuffer) == 0) {
    // Mật khẩu đúng, reset biến đếm lỗi
    failedChangeAttempts = 0;
    setNewPassword();
  } else {
    // Mật khẩu sai, tăng số lần nhập sai
    failedChangeAttempts++;
    
    lcd.clear();
    if (failedChangeAttempts >= maxChangeAttempts) {
      // Đã nhập sai quá số lần cho phép, kích hoạt khóa
      lcd.print("Sai qua nhieu lan!");
      lcd.setCursor(0, 1);
      lcd.print("He thong bi khoa");
      delay(2000);
      
      // Kích hoạt khóa hệ thống
      activateLock();
    } else {
      // Hiển thị thông báo sai mật khẩu và số lần còn lại
      lcd.print("Sai mat khau cu!");
      lcd.setCursor(0, 1);
      lcd.print("Con ");
      lcd.print(maxChangeAttempts - failedChangeAttempts);
      lcd.print(" lan thu");
      delay(2000);
      clearInput();
    }
  }
}

/**
 * Thiết lập mật khẩu mới với xác thực
 */
void setNewPassword() {
  // Bước 1: Nhập mật khẩu mới
  lcd.clear();
  displayMessage("Nhap mat khau moi:", 0, 0);
  displayMessage("Chi nhap so (0-9)", 1, 0);
  delay(1000);
  
  lcd.clear();
  displayMessage("Nhap mat khau moi:", 0, 0);
  //displayMessage("B: Huy", 1, 0);
  
  newPassLength = 0;
  memset(newPassBuffer, 0, sizeof(newPassBuffer));

  while (true) {
    char key = keypad.getKey();
    Serial.println(key);
    if (key) {
      if (key == 'B') {
        // Thêm chức năng hủy khi nhấn phím B
        lcd.clear();
        lcd.print("Da huy doi MK!");
        delay(1500);
        clearInput();
        return;
      } else if (key == '#') break;
      else if (key == 'D' && newPassLength > 0) {
        newPassBuffer[--newPassLength] = '\0';
        lcd.setCursor(newPassLength, 1);
        lcd.print(' ');
        lcd.setCursor(newPassLength, 1);
      } else if (key >= '0' && key <= '9' && newPassLength < sizeof(newPassBuffer) - 1) {
        // Chỉ chấp nhận các chữ số từ 0 đến 9
        newPassBuffer[newPassLength++] = key;
        lcd.setCursor(newPassLength - 1, 1);
        lcd.print('*');
      }
      // Bỏ qua các phím không phải số
    }
  }

  // Kiểm tra độ dài của mật khẩu
  if (newPassLength < 4) {
    lcd.clear();
    lcd.print("Mat khau qua ngan");
    lcd.setCursor(0, 1);
    lcd.print("Toi thieu 4 ky tu");
    delay(2000);
    setNewPassword(); // Nhập lại
    return;
  }

  // Bước 2: Xác nhận mật khẩu mới
  lcd.clear();
  lcd.print("Xac nhan MK moi:");
  lcd.setCursor(0, 1);
  //lcd.print("B: Huy");
  
  char confirmPassword[10] = "";
  int confirmLength = 0;

  while (true) {
    char key = keypad.getKey();
    Serial.println(key);
    if (key) {
      if (key == 'B') {
        // Thêm chức năng hủy khi nhấn phím B
        lcd.clear();
        lcd.print("Da huy doi MK!");
        delay(1500);
        clearInput();
        return;
      } else if (key == '#') break;
      else if (key == 'D' && confirmLength > 0) {
        confirmPassword[--confirmLength] = '\0';
        lcd.setCursor(confirmLength, 1);
        lcd.print(' ');
        lcd.setCursor(confirmLength, 1);
      } else if (key >= '0' && key <= '9' && confirmLength < sizeof(confirmPassword) - 1) {
        // Chỉ chấp nhận các chữ số từ 0 đến 9
        confirmPassword[confirmLength++] = key;
        lcd.setCursor(confirmLength - 1, 1);
        lcd.print('*');
      }
    }
  }

  // Bước 3: Kiểm tra xác thực
  if (strcmp(newPassBuffer, confirmPassword) == 0) {
    failedChangeAttempts = 0;  // Reset counter on successful password change
    
    strcpy(passwordBuffer, newPassBuffer);
    
    // Lưu mật khẩu mới vào EEPROM
    savePasswordToEEPROM(passwordBuffer);
    
    Serial.println("Mật khẩu mới: " + String(passwordBuffer));
    
    lcd.clear();
    // Sử dụng hàm hiển thị thông báo mới
    displayMessage("Doi mat khau thanh cong!", 0, 2000);
    
    if(!doorOpen){
      clearInput();
    } else {
      lcd.clear();
      lcd.print("Cua dang mo!");
    }  
  } else {
    lcd.clear();
    lcd.print("MK khong khop!");
    lcd.setCursor(0, 1);
    lcd.print("Vui long thu lai");
    delay(2000);
    setNewPassword();
  }
}


 // Xử lý cảnh báo khi cửa mở quá lâu
void handleDoorAlarm() {
  if (doorOpen && !isLocked) {
    // Kiểm tra xem cửa đã mở quá lâu chưa
    if (!isWarning && millis() - doorOpenTime > warnDelay) {
      // Bắt đầu cảnh báo
      isWarning = true;
      lcd.clear();
      lcd.print("Canh bao!");
    }
    
    // Nhấp nháy LED nếu đang trong tình trạng cảnh báo
    if (isWarning && millis() - lastBlinkTime > blinkInterval) {
      lastBlinkTime = millis();
      ledState = !ledState;
      digitalWrite(ledAlarmPin, ledState ? HIGH : LOW);
    }
    
    // Đảm bảo LCD luôn sáng khi có cảnh báo
    if (isWarning) {
      wakeLCD();
    }
  }
}

//Mở cửa - tiết kiệm năng lượng servo
void openDoor() {
  updateActivityTime(); // Cập nhật thời gian hoạt động
  wakeLCD();           // Đảm bảo LCD sáng khi mở cửa
  doorOpen = true;
  
  // Hiển thị thông báo mở cửa lên Serial (không có thời gian)
  Serial.println(">>> CỬA ĐƯỢC MỞ");
  
  // Gửi thông báo cửa mở đến ESP8266
  espSerial.println("DOOR:OPEN");
  
  // Chỉ kết nối servo khi cần sử dụng
  doorServo.attach(servoPin);
  doorServo.write(90);
  
  lcd.clear();
  displayMessage("Cua da mo!", 0, 1000);
  
  // Lưu thời điểm cửa được mở
  doorOpenTime = millis();
  isWarning = false;
  
  // Tắt LED cảnh báo
  digitalWrite(ledAlarmPin, LOW);
  
  // Chờ cho servo đến vị trí
  delay(1000);
  
  // Ngắt kết nối servo để tiết kiệm điện
  doorServo.detach();
}

// Đóng cửa - tiết kiệm năng lượng servo
void closeDoor() {
  updateActivityTime(); // Cập nhật thời gian hoạt động
  wakeLCD();           // Đảm bảo LCD sáng khi đóng cửa
  doorOpen = false;
  
  // Tính thời gian đã mở cửa
  unsigned long openDuration = (millis() - doorOpenTime) / 1000; // Đổi sang giây
  
  Serial.print(">>> CỬA ĐƯỢC ĐÓNG - Thời gian mở: ");
  Serial.print(openDuration);
  Serial.println(" giây");
  
  // Gửi thông báo cửa đóng và thời gian đã mở đến ESP8266
  espSerial.print("DOOR:CLOSE:");
  espSerial.print(openDuration);
  espSerial.println();
  
  // Chỉ kết nối servo khi cần sử dụng
  doorServo.attach(servoPin);
  doorServo.write(0);
  
  // Tắt cảnh báo
  isWarning = false;
  digitalWrite(ledAlarmPin, LOW);
  
  lcd.clear();
  displayMessage("Cua da dong!", 0, 1000); // Sử dụng displayMessage thay vì lcd.print
  
  // Chờ cho servo đến vị trí
  delay(1000);
  
  // Ngắt kết nối servo để tiết kiệm điện
  doorServo.detach();
  
  clearInput();
}

/**
 * Xóa mật khẩu đã nhập
 */
void clearInput() {
  memset(inputBuffer, 0, sizeof(inputBuffer));
  inputLength = 0;
  lcd.clear();
  lcd.print(F("Nhap mat khau:"));
}

/**
 * Hàm khởi tạo servo - Quay servo 1 vòng 180 độ rồi về vị trí 0
 */
void stServo() {
  // Gắn servo
  doorServo.attach(servoPin);
  
  // Hiển thị thông báo khởi động
  lcd.clear();
  lcd.print("Khoi dong...");
  lcd.setCursor(0, 1);
  lcd.print("               "); // Xóa dòng dưới để chuẩn bị thanh tiến độ
  
  // Đảm bảo servo ở vị trí 0
  doorServo.write(0);
  delay(1000);
  
  // Quay từ 0 đến 180 độ
  for (int i = 0; i <= 180; i += 10) {
    doorServo.write(i);
    
    // Hiển thị thanh tiến độ: Ánh xạ góc 0-180 thành vị trí 0-15 trên LCD
    int progressPosition = map(i, 0, 180, 0, 15);
    
    // Cập nhật thanh tiến độ trên LCD
    lcd.setCursor(0, 1);
    for (int j = 0; j <= progressPosition; j++) {
      lcd.print(">");
    }
    
    delay(50); // Tốc độ quay
  }
  
  // Dừng ở 180 độ một chút
  delay(500);
  
  // Xóa thanh tiến độ
  lcd.setCursor(0, 1);
  lcd.print("                ");
  delay(100);
  // Quay từ 180 về 0 độ
  for (int i = 180; i >= 0; i -= 10) {
    doorServo.write(i);
    
    // Hiển thị thanh tiến độ ngược lại
    int progressPosition = map(i, 0, 180, 15, 0);
    
    // Cập nhật thanh tiến độ trên LCD
    lcd.setCursor(0, 1);
    for (int j = 0; j <= progressPosition; j++) {
      lcd.print(">");
    }
    
    delay(50);
  }
  
  // Dừng ở vị trí 0
  delay(500);
  doorServo.write(0);
  
  // Gửi thông báo khởi động thành công
  lcd.clear();
  displayMessage("He thong san sang", 0, 1500); // Thêm tham số line và delay thiếu
  lcd.clear();
  
  // Ngắt kết nối servo để tiết kiệm điện
  doorServo.detach();
  clearInput();
}

/**
 * Lưu mật khẩu vào EEPROM
 */
void savePasswordToEEPROM(char* pass) {
  // Lưu cờ xác nhận dữ liệu hợp lệ
  EEPROM.write(EEPROM_PASSWORD_VALID_ADDR, EEPROM_VALID_FLAG);
  
  // Lưu độ dài mật khẩu
  EEPROM.write(EEPROM_PASSWORD_LENGTH_ADDR, strlen(pass));
  
  // Lưu từng ký tự của mật khẩu
  for (int i = 0; i < strlen(pass); i++) {
    EEPROM.write(EEPROM_PASSWORD_START_ADDR + i, pass[i]);
  }
  
  // Commit cho ESP8266/ESP32
  // #ifdef ESP8266
  // EEPROM.commit();
  // #endif
  
  Serial.println("Đã lưu mật khẩu vào EEPROM: " + String(pass));
}

/**
 * Đọc mật khẩu từ EEPROM
 */
void loadPasswordFromEEPROM() {
  // Kiểm tra cờ xác nhận
  byte validFlag = EEPROM.read(EEPROM_PASSWORD_VALID_ADDR);
  
  if (validFlag == EEPROM_VALID_FLAG) {
    // Đọc độ dài mật khẩu
    byte passLength = EEPROM.read(EEPROM_PASSWORD_LENGTH_ADDR);
    
    // Đảm bảo độ dài hợp lệ
    if (passLength > 0 && passLength < sizeof(passwordBuffer)) {
      // Đọc từng ký tự mật khẩu
      for (int i = 0; i < passLength; i++) {
        passwordBuffer[i] = char(EEPROM.read(EEPROM_PASSWORD_START_ADDR + i));
      }
      passwordBuffer[passLength] = '\0'; // Kết thúc chuỗi
      
      // Cập nhật mật khẩu
      Serial.println("Đã đọc mật khẩu từ EEPROM: " + String(passwordBuffer));
    } else {
      // Nếu độ dài không hợp lệ, sử dụng mật khẩu mặc định
      strcpy(passwordBuffer, DEFAULT_PASSWORD);
      Serial.println("Độ dài mật khẩu không hợp lệ, sử dụng mật khẩu mặc định");
    }
  } else {
    // Không có dữ liệu hợp lệ trong EEPROM, sử dụng mật khẩu mặc định
    strcpy(passwordBuffer, DEFAULT_PASSWORD);
    Serial.println("Không tìm thấy mật khẩu trong EEPROM, sử dụng mật khẩu mặc định");
    
    // Lưu mật khẩu mặc định vào EEPROM
    savePasswordToEEPROM(passwordBuffer);
  }
}

/**
 * Khôi phục về mật khẩu mặc định
 */
void resetPassword() {
  lcd.clear();
  lcd.print("Khoi phuc MK?");
  lcd.setCursor(0, 1);
  lcd.print("A:OK, B:Huy");
  
  while (true) {
    char key = keypad.getKey();
    if (key == 'A') {
      // Khôi phục mật khẩu mặc định
      strcpy(passwordBuffer, DEFAULT_PASSWORD);
      savePasswordToEEPROM(passwordBuffer);
      
      lcd.clear();
      lcd.print("Da khoi phuc MK");
      lcd.setCursor(0, 1);
      lcd.print("Mac dinh: " + String(passwordBuffer));
      delay(3000);
      clearInput();
      return;
    } else if (key == 'B') {
      // Hủy khôi phục
      clearInput();
      return;
    }
  }
}

/**
 * Cập nhật thời gian hoạt động cuối cùng
 */
void updateActivityTime() {
  lastActivityTime = millis();
}

/**
 * Đánh thức màn hình LCD (bật đèn nền)
 */
void wakeLCD() {
  if (!isLCDBacklightOn) {
    lcd.backlight();
    isLCDBacklightOn = true;
  }
  updateActivityTime();
}

/**
 * Xử lý tiết kiệm điện cho LCD - tắt đèn nền sau thời gian không hoạt động
 */
void handleLCDPowerSaving() {
  // Chỉ tắt đèn nền khi không có hoạt động nào trong LCD_TIMEOUT
  if (isLCDBacklightOn && !isWarning && !doorOpen && !isLocked) {
    if (millis() - lastActivityTime > 30000) {
      lcd.noBacklight();
      isLCDBacklightOn = false;
    }
  }
}
