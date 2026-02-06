#include "esp_camera.h"
#include <WiFi.h>
#include <HTTPClient.h>

// ===========================
// Select camera model in board_config.h
// ===========================
#include "board_config.h"

// ===========================
// Enter your WiFi credentials
// ===========================
const char *ssid = "Benteng";
const char *password = "benteng888";

// ===========================
// Remote server configuration
// ===========================
// 将此改为你的服务器地址
const char *serverHost = "8.138.153.24";  // 服务器IP或域名
const int serverPort = 3000;                // 服务器端口
const char *serverPath = "/stream";         // 推流路径

// 推流间隔（毫秒）
const unsigned long streamInterval = 100;   // 10 FPS

void startCameraServer();
void setupLedFlash();

// 远程推流相关
HTTPClient http;
String serverUrl;
bool streamEnabled = true;
unsigned long lastStreamTime = 0;

void setup() {
  Serial.begin(9600);
  Serial.setDebugOutput(true);
  Serial.println();

  // 构建服务器URL
  serverUrl = "http://";
  serverUrl += serverHost;
  serverUrl += ":";
  serverUrl += serverPort;
  serverUrl += serverPath;

  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.frame_size = FRAMESIZE_UXGA;
  config.pixel_format = PIXFORMAT_JPEG;
  config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  config.fb_location = CAMERA_FB_IN_PSRAM;
  config.jpeg_quality = 12;
  config.fb_count = 1;

  // 如果存在PSRAM，使用UXGA分辨率和更高质量
  if (config.pixel_format == PIXFORMAT_JPEG) {
    if (psramFound()) {
      config.jpeg_quality = 10;
      config.fb_count = 2;
      config.grab_mode = CAMERA_GRAB_LATEST;
    } else {
      // PSRAM不可用时限制帧大小
      config.frame_size = FRAMESIZE_SVGA;
      config.fb_location = CAMERA_FB_IN_DRAM;
    }
  } else {
    // 人脸检测/识别的最佳选项
    config.frame_size = FRAMESIZE_240X240;
#if CONFIG_IDF_TARGET_ESP32S3
    config.fb_count = 2;
#endif
  }

#if defined(CAMERA_MODEL_ESP_EYE)
  pinMode(13, INPUT_PULLUP);
  pinMode(14, INPUT_PULLUP);
#endif

  // 摄像头初始化
  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed with error 0x%x", err);
    return;
  }

  sensor_t *s = esp_camera_sensor_get();
  // 初始传感器垂直翻转且颜色饱和
  if (s->id.PID == OV3660_PID) {
    s->set_vflip(s, 1);        // 翻转回来
    s->set_brightness(s, 1);   // 稍微提高亮度
    s->set_saturation(s, -2);  // 降低饱和度
  }
  // 降低帧大小以提高初始帧率
  if (config.pixel_format == PIXFORMAT_JPEG) {
    s->set_framesize(s, FRAMESIZE_QVGA);
  }

#if defined(CAMERA_MODEL_M5STACK_WIDE) || defined(CAMERA_MODEL_M5STACK_ESP32CAM)
  s->set_vflip(s, 1);
  s->set_hmirror(s, 1);
#endif

#if defined(CAMERA_MODEL_ESP32S3_EYE)
  s->set_vflip(s, 1);
#endif

// 如果camera_pins.h中定义了LED引脚，则设置LED闪光灯
#if defined(LED_GPIO_NUM)
  setupLedFlash();
#endif

  WiFi.begin(ssid, password);
  WiFi.setSleep(false);

  Serial.print("WiFi connecting");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("");
  Serial.println("WiFi connected");

  Serial.print("Camera Ready! Use 'http://");
  Serial.print(WiFi.localIP());
  Serial.println("' to connect");

  Serial.println("\n=== Remote Streaming Configuration ===");
  Serial.print("Server URL: ");
  Serial.println(serverUrl.c_str());
  Serial.print("Stream interval: ");
  Serial.print(streamInterval);
  Serial.println(" ms");
  Serial.println("======================================\n");
}

void streamToServer() {
  if (!streamEnabled) {
    return;
  }

  // 获取摄像头帧
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) {
    Serial.println("Camera capture failed");
    return;
  }

  // 确保是JPEG格式
  if (fb->format != PIXFORMAT_JPEG) {
    Serial.println("Non-JPEG format not supported for streaming");
    esp_camera_fb_return(fb);
    return;
  }

  // 准备HTTP请求
  http.begin(serverUrl);
  http.addHeader("Content-Type", "image/jpeg");
  http.addHeader("X-Camera-ID", WiFi.macAddress());  // 使用MAC地址作为摄像头ID
  http.addHeader("X-Timestamp", String(millis()));

  // 发送JPEG帧
  int httpResponseCode = http.POST(fb->buf, fb->len);

  if (httpResponseCode > 0) {
    static int errorCount = 0;
    if (errorCount > 0) {
      Serial.printf("Stream recovered after %d errors\n", errorCount);
      errorCount = 0;
    }
  } else {
    static unsigned long lastErrorPrint = 0;
    if (millis() - lastErrorPrint > 5000) {  // 每5秒打印一次错误
      Serial.printf("Stream error: %s\n", http.errorToString(httpResponseCode).c_str());
      lastErrorPrint = millis();
    }
  }

  http.end();
  esp_camera_fb_return(fb);
}

void loop() {
  unsigned long currentTime = millis();

  // 定时推流到服务器
  if (currentTime - lastStreamTime >= streamInterval) {
    lastStreamTime = currentTime;
    streamToServer();
  }

  // 短暂延迟让出CPU时间
  delay(10);
}
