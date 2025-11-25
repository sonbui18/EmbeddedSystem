// #define BLYNK_TEMPLATE_ID "TMPL6mflgoyQL"
// #define BLYNK_TEMPLATE_NAME "KHOACUA"
// #define BLYNK_AUTH_TOKEN "fw4LfFWsC5lj92iNBynrGprpeQAb6YN2"
#define BLYNK_TEMPLATE_ID "TMPL6xSFoMfQj"
#define BLYNK_TEMPLATE_NAME "Door"
#define BLYNK_AUTH_TOKEN "7EuqYSxH8SedVmUQt09Jb96olvJ66wCO"
#define BLYNK_PRINT Serial

#include <ESP8266WiFi.h>
#include <BlynkSimpleEsp8266.h>
#include <SoftwareSerial.h>
#include <Wire.h>
#include <RTClib.h> 

// Thông tin WiFi
char ssid[] = "OPPO Reno11 5G"; 
char pass[] = "tih081844";

// Định nghĩa chân kết nối với Arduino UNO
#define RX_PIN D4  // Kết nối với TX của Arduino (A0)
#define TX_PIN D3  // Kết nối với RX của Arduino (A1)

SoftwareSerial arduinoSerial(RX_PIN, TX_PIN); // RX, TX

// Tạo đối tượng RTC
RTC_DS1307 rtc;

// Biến lưu thời gian cuối cùng cập nhật RTC
unsigned long lastRTCPrint = 0;
const int RTC_PRINT_INTERVAL = 1000; // Cập nhật thời gian mỗi 1 giây

// Thêm biến lưu trạng thái cửa và thời gian
bool isDoorOpen = false;
DateTime doorOpenedTime;
unsigned long doorOpenDuration = 0;

// Virtual pins cho Blynk - chỉ giữ lại V0, V1, V2
#define DOOR_STATUS_PIN V0       // Label hiển thị trạng thái cửa
#define DOOR_TIME_PIN V1         // Label hiển thị thời gian mở cửa
#define DOOR_DURATION_PIN V2     // Label hiển thị thời gian mở cửa đã trôi qua
#define CURRENT_TIME_PIN V7      // Label hiển thị thời gian hiện tại từ RTC
#define DOOR_HISTORY_PIN V8      // Terminal widget hiển thị lịch sử mở cửa
#define DOOR_STATE_PIN V9        // DataStream để theo dõi trạng thái cửa (1=mở, 0=đóng)

// Thêm định nghĩa các Event ID
#define DOOR_OPEN_EVENT "door_open_event"    // Event ID khi cửa mở
#define DOOR_CLOSE_EVENT "door_close_event"  // Event ID khi cửa đóng

// Timer cho Blynk
BlynkTimer timer;

// Thêm biến flag để kiểm soát cập nhật từ phần cứng
bool isUpdatingFromHardware = false;

void setup() {
  // Khởi tạo Serial chính để debug
  Serial.begin(115200);
  Serial.println("ESP8266 đang khởi động...");
  
  // Khởi tạo kết nối Serial với Arduino
  arduinoSerial.begin(9600);
  
  // Khởi tạo I2C
  Wire.begin(D6, D5); // Sử dụng D5(SCL) và D6(SDA) cho ESP8266
  
  // Khởi tạo RTC
  if (!rtc.begin()) {
    Serial.println("Không tìm thấy RTC!");
    Serial.println("Kiểm tra kết nối và khởi động lại");
    //while (1);
  }
  
  // Đặt thời gian nếu RTC chưa chạy
  if (!rtc.isrunning()) {
    Serial.println("RTC chưa chạy, đang đặt thời gian từ thời gian biên dịch...");
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  }
  
  Serial.println("RTC đã sẵn sàng");
  
  // Kết nối với Blynk
  Serial.println("Đang kết nối với Blynk...");
  Blynk.begin(BLYNK_AUTH_TOKEN, ssid, pass);
  Serial.println("Đã kết nối với Blynk!");
  
  // Thiết lập timer cập nhật thời gian đã mở cửa trên Blynk
  timer.setInterval(1000L, updateDoorOpenDuration);
  
  // Thêm timer cập nhật thời gian hiện tại mỗi giây
  timer.setInterval(1000L, updateCurrentTime);
  
  // Khởi tạo giá trị cho Blynk
  Blynk.virtualWrite(DOOR_STATUS_PIN, "Cửa đóng");
  
  // Cập nhật thời gian hiện tại ngay lập tức
  updateCurrentTime();
  
  // Xóa lịch sử terminal widget khi bắt đầu
  Blynk.virtualWrite(DOOR_HISTORY_PIN, "clr");
  // Thêm tiêu đề cho Terminal
  Blynk.virtualWrite(DOOR_HISTORY_PIN, "=== LỊCH SỬ MỞ CỬA ===\n");
}

void loop() {
  Blynk.run();       // Chạy Blynk
  timer.run();       // Chạy timer Blynk
  
  // Kiểm tra nếu có dữ liệu từ Arduino UNO
  if (arduinoSerial.available() > 0) {
    String message = arduinoSerial.readStringUntil('\n');
    
    // Xử lý các thông điệp đặc biệt
    if (message.startsWith("DOOR:OPEN")) {
      // Lưu thời điểm mở cửa
      doorOpenedTime = rtc.now();
      isDoorOpen = true;
      printDoorOpenedMessage();
      updateBlynkDoorStatus();
      // Thêm vào lịch sử
      addDoorEventToHistory(true);
    } 
    else if (message.startsWith("DOOR:CLOSE:")) {
      // Lấy thời gian cửa đã mở từ thông báo
      doorOpenDuration = message.substring(11).toInt();
      isDoorOpen = false;
      printDoorClosedMessage();
      updateBlynkDoorStatus();
      // Thêm vào lịch sử
      addDoorEventToHistory(false);
    }
    else {
      // Các thông báo thông thường
      Serial.print("Nhận từ Arduino: ");
      Serial.println(message);
    }
  }
  
  // Hiển thị thời gian từ RTC định kỳ
  if (millis() - lastRTCPrint >= RTC_PRINT_INTERVAL) {
    lastRTCPrint = millis();
    // Chỉ hiển thị thời gian RTC khi không có sự kiện đặc biệt
    if (!isDoorOpen) {
      printRTCTime();
    }
  }
}

/**
 * Xử lý khi người dùng tương tác với Switch trong app Blynk
 */
BLYNK_WRITE(V9) {
  // Bỏ qua sự kiện nếu đang cập nhật từ phần cứng
  if (isUpdatingFromHardware) {
    return;
  }
  
  int switchState = param.asInt(); // Đọc trạng thái switch (0=OFF, 1=ON)
  
  if (switchState == 1) {
    // Switch bật - gửi lệnh mở cửa
    if (!isDoorOpen) {
      Serial.println("Lệnh mở cửa từ xa qua Blynk!");
      
      // Gửi lệnh mở cửa tới Arduino
      arduinoSerial.println("REMOTE:OPEN");
      
      // Hiển thị trên Terminal
      Blynk.virtualWrite(DOOR_HISTORY_PIN, "Lệnh mở cửa từ xa - Blynk\n");
    }
  } else {
    // Switch tắt - gửi lệnh đóng cửa
    if (isDoorOpen) {
      Serial.println("Lệnh đóng cửa từ xa qua Blynk!");
      
      // Gửi lệnh đóng cửa tới Arduino
      arduinoSerial.println("REMOTE:CLOSE");
      
      // Hiển thị trên Terminal
      Blynk.virtualWrite(DOOR_HISTORY_PIN, "Lệnh đóng cửa từ xa - Blynk\n");
    }
  }
}

// Cập nhật hàm để đồng bộ trạng thái thực tế của cửa với Switch
void updateBlynkDoorStatus() {
  isUpdatingFromHardware = true;  // Đánh dấu đang cập nhật từ phần cứng
  
  if (isDoorOpen) {
    Blynk.virtualWrite(DOOR_STATUS_PIN, "Cửa đang mở");
    Blynk.virtualWrite(DOOR_STATE_PIN, 1);  // Đồng bộ switch sang ON
    
    // Format thời gian mở cửa
    char timeStr[20];
    sprintf(timeStr, "%02d:%02d:%02d %02d/%02d/%04d", 
            doorOpenedTime.hour(), doorOpenedTime.minute(), doorOpenedTime.second(),
            doorOpenedTime.day(), doorOpenedTime.month(), doorOpenedTime.year());
    
    Blynk.virtualWrite(DOOR_TIME_PIN, String(timeStr));
  } else {
    Blynk.virtualWrite(DOOR_STATUS_PIN, "Cửa đóng");
    Blynk.virtualWrite(DOOR_STATE_PIN, 0);  // Đồng bộ switch sang OFF
    Blynk.virtualWrite(DOOR_DURATION_PIN, String(doorOpenDuration) + " giây");
  }
  
  // Sau khi cập nhật xong, đặt lại cờ sau một khoảng thời gian ngắn
  timer.setTimeout(100L, []() {
    isUpdatingFromHardware = false;
  });
}

/**
 * Cập nhật thời gian đã mở cửa liên tục trên Blynk
 */
void updateDoorOpenDuration() {
  if (isDoorOpen) {
    // Tính thời gian đã mở
    DateTime now = rtc.now();
    TimeSpan duration = now - doorOpenedTime;
    
    // Hiển thị thời gian đã mở
    Blynk.virtualWrite(DOOR_DURATION_PIN, String(duration.totalseconds()) + " giây");
  }
}

/**
 * Cập nhật thời gian hiện tại từ RTC lên Blynk
 */
void updateCurrentTime() {
  DateTime now = rtc.now();
  
  // Format thời gian đầy đủ
  char timeStr[25];
  sprintf(timeStr, "%02d:%02d:%02d %02d/%02d/%04d", 
          now.hour(), now.minute(), now.second(),
          now.day(), now.month(), now.year());
  
  // Gửi lên Blynk
  Blynk.virtualWrite(CURRENT_TIME_PIN, String(timeStr));
}

/**
 * Hiển thị thông báo khi cửa mở
 */
void printDoorOpenedMessage() {
  Serial.println("\n==================================");
  Serial.print("CỬA ĐÃ MỞ lúc: ");
  printDateTime(doorOpenedTime);
  Serial.println("==================================\n");
}

/**
 * Hiển thị thông báo khi cửa đóng
 */
void printDoorClosedMessage() {
  Serial.println("\n==================================");
  Serial.print("CỬA ĐÃ ĐÓNG sau ");
  Serial.print(doorOpenDuration);
  Serial.println(" giây");
  Serial.print("Thời điểm mở: ");
  printDateTime(doorOpenedTime);
  Serial.println("==================================\n");
}

/**
 * Hiển thị thời gian cụ thể
 */
void printDateTime(DateTime dt) {
  // In giờ:phút:giây
  if (dt.hour() < 10) Serial.print('0');
  Serial.print(dt.hour());
  Serial.print(':');
  
  if (dt.minute() < 10) Serial.print('0');
  Serial.print(dt.minute());
  Serial.print(':');
  
  if (dt.second() < 10) Serial.print('0');
  Serial.print(dt.second());
  
  // In ngày/tháng/năm
  Serial.print(" ngày ");
  Serial.print(dt.day());
  Serial.print('/');
  Serial.print(dt.month());
  Serial.print('/');
  Serial.println(dt.year());
}

/**
 * Hiển thị thời gian từ RTC
 */
void printRTCTime() {
  DateTime now = rtc.now();
  
  Serial.print("Thời gian RTC: ");
  
  // In giờ:phút:giây
  if (now.hour() < 10) Serial.print('0');
  Serial.print(now.hour());
  Serial.print(':');
  
  if (now.minute() < 10) Serial.print('0');
  Serial.print(now.minute());
  Serial.print(':');
  
  if (now.second() < 10) Serial.print('0');
  Serial.print(now.second());
  
  // In ngày/tháng/năm
  Serial.print(" ");
  Serial.print(now.day());
  Serial.print('/');
  Serial.print(now.month());
  Serial.print('/');
  Serial.println(now.year());
}

/**
 * Thêm vào lịch sử mở cửa trên Blynk
 */
void addDoorEventToHistory(bool isOpen) {
  char logEntry[100];
  DateTime now = rtc.now();
  
  if (isOpen) {
    // Định dạng: "Mở: 12:34:56 01/01/2023"
    sprintf(logEntry, "Mở: %02d:%02d:%02d %02d/%02d/%04d", 
            now.hour(), now.minute(), now.second(),
            now.day(), now.month(), now.year());
            
    // Cập nhật trạng thái cửa để Automation phát hiện
    Blynk.virtualWrite(DOOR_STATE_PIN, 1);  // 1 = cửa mở
            
    // Vẫn giữ event thông báo như trước
    String notifyMessage = String("CẢNH BÁO: Cửa đã được mở lúc ") + 
                           String(now.hour()) + ":" + 
                           String(now.minute());
    Blynk.logEvent(DOOR_OPEN_EVENT, notifyMessage);
  } else {
    // Định dạng: "Đóng: %02d:%02d:%02d %02d/%02d/%04d (mở %lu giây)", 
    sprintf(logEntry, "Đóng: %02d:%02d:%02d %02d/%02d/%04d (mở %lu giây)", 
            now.hour(), now.minute(), now.second(),
            now.day(), now.month(), now.year(),
            doorOpenDuration);
            
    // Cập nhật trạng thái cửa để Automation phát hiện
    Blynk.virtualWrite(DOOR_STATE_PIN, 0);  // 0 = cửa đóng
            
    // Vẫn giữ event thông báo như trước
    String notifyMessage = String("Cửa đã đóng sau ") + 
                           String(doorOpenDuration) + " giây";
    Blynk.logEvent(DOOR_CLOSE_EVENT, notifyMessage);
  }
  
  // Gửi đến Terminal widget
  Blynk.virtualWrite(DOOR_HISTORY_PIN, logEntry);
  Blynk.virtualWrite(DOOR_HISTORY_PIN, "\n");
}