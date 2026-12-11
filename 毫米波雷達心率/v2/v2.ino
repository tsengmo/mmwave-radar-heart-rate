/*
  ESP32 + R60ABD1 毫米波雷達
  功能：讀取心率與呼吸率，定時寫入 Google Sheets (無人體狀態欄位)
*/

#include <WiFi.h>
#include <HTTPClient.h>
#include <HardwareSerial.h>

// --- Wi-Fi 設定 ---
const char* ssid     = "YOUR_WIFI_SSID";     // 填入你的 Wi-Fi 名稱
const char* password = "YOUR_WIFI_PASSWORD"; // 填入你的 Wi-Fi 密碼

// --- Google Apps Script 網址 ---
const String GOOGLE_SCRIPT_URL = "https://script.google.com/macros/s/AKfycbwEfdcFS8-OXNqyY2AoYeCbDn7GQAOrh0AlueKIDQqjOTbc3JC_ySJGw6X4Z6knd8nl/exec";

// --- 雷達 UART 設定 (Serial2: GPIO 16 RX / GPIO 17 TX) ---
#define RADAR_RX_PIN 16  // 接雷達 TX
#define RADAR_TX_PIN 17  // 接雷達 RX

#define MAX_PACKET_LEN 32
uint8_t packetBuf[MAX_PACKET_LEN];
uint8_t bufIndex = 0;

// 只保留心率與呼吸全域變數
uint8_t currentHeartRate  = 0;
uint8_t currentBreathRate = 0;

unsigned long lastUploadTime = 0;
const unsigned long UPLOAD_INTERVAL = 5000; // 每 5 秒自動記錄一次到 Google Sheet

void setup() {
  Serial.begin(115200);
  while (!Serial) delay(10);

  Serial.println("\n=============================================");
  Serial.println("  ESP32 + R60ABD1 心率與呼吸 Google Sheet 系統");
  Serial.println("=============================================\n");

  // 初始化雷達串口
  Serial2.begin(115200, SERIAL_8N1, RADAR_RX_PIN, RADAR_TX_PIN);

  // 連線 Wi-Fi
  WiFi.begin(ssid, password);
  Serial.print("Connecting to Wi-Fi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWi-Fi Connected! IP: " + WiFi.localIP().toString());
}

void loop() {
  // 1. 讀取並解析雷達數據
  readRadarData();

  // 2. 定時上傳至 Google Sheet
  if (millis() - lastUploadTime >= UPLOAD_INTERVAL) {
    lastUploadTime = millis();
    if (WiFi.status() == WL_CONNECTED) {
      sendDataToGoogleSheet();
    } else {
      Serial.println("⚠️ Wi-Fi 連線中斷，無法上傳！");
    }
  }
}

// 讀取 Serial2 雷達封包
void readRadarData() {
  while (Serial2.available() > 0) {
    uint8_t b = Serial2.read();

    if (bufIndex == 0) {
      if (b == 0x53) packetBuf[bufIndex++] = b;
      continue;
    }
    if (bufIndex == 1) {
      if (b == 0x59) packetBuf[bufIndex++] = b;
      else bufIndex = 0;
      continue;
    }

    packetBuf[bufIndex++] = b;

    // 檢查結尾 0x54 0x43
    if (bufIndex >= 8 && packetBuf[bufIndex - 2] == 0x54 && packetBuf[bufIndex - 1] == 0x43) {
      parseCompletePacket(packetBuf, bufIndex);
      bufIndex = 0;
    }

    if (bufIndex >= MAX_PACKET_LEN) bufIndex = 0;
  }
}

// 解析雷達數據封包 (僅處理心率 0x85 與呼吸 0x81)
void parseCompletePacket(uint8_t* p, uint8_t len) {
  uint8_t controlCmd = p[2];
  uint8_t commandID  = p[3];

  // 1. 心率數據 (0x85)
  if (controlCmd == 0x85 && (commandID == 0x02 || commandID == 0x01)) {
    uint8_t hr = p[6];
    if (hr >= 40 && hr <= 180) {
      currentHeartRate = hr;
      Serial.print("❤️ [即時心率]: ");
      Serial.print(currentHeartRate);
      Serial.println(" BPM");
    }
  }
  // 2. 呼吸數據 (0x81)
  else if (controlCmd == 0x81 && (commandID == 0x02 || commandID == 0x01)) {
    uint8_t br = p[6];
    if (br > 0 && br < 60) {
      currentBreathRate = br;
      Serial.print("🫁 [即時呼吸]: ");
      Serial.print(currentBreathRate);
      Serial.println(" 次/分");
    }
  }
}

// 發送純數字 JSON 數據至 Google Sheet
void sendDataToGoogleSheet() {
  HTTPClient http;

  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.begin(GOOGLE_SCRIPT_URL);
  http.addHeader("Content-Type", "application/json");

  // 只打包心率與呼吸率
  String jsonPayload = "{";
  jsonPayload += "\"heartRate\":" + String(currentHeartRate) + ",";
  jsonPayload += "\"breathRate\":" + String(currentBreathRate);
  jsonPayload += "}";

  Serial.println("\n[Google Sheet] 正在發送數據: " + jsonPayload);
  int httpCode = http.POST(jsonPayload);

  if (httpCode > 0) {
    Serial.printf("[Google Sheet] 伺服器回應碼: %d\n\n", httpCode);
  } else {
    Serial.printf("[Google Sheet] POST 失敗，錯誤碼: %s\n\n", http.errorToString(httpCode).c_str());
  }

  http.end();
}
