/*
 Name:		Camera.ino
 Created:	10/13/2025 10:59:11 PM
 Author:	Vladivarius
*/
#include "esp_camera.h"
#include <WiFi.h>
/*********
  Adapted from Random Nerd Tutorials (based on Espressif esp32-camera examples)
  Full details: https://randomnerdtutorials.com/esp32-cam-video-streaming-web-server-camera-home-assistant/

  IMPORTANT!!!
   - Select Board "AI Thinker ESP32-CAM"
   - GPIO 0 must be connected to GND to upload a sketch
   - After connecting GPIO 0 to GND, press the ESP32-CAM on-board RESET button to put your board in flashing mode
*********/

#include "esp_camera.h"
#include <WiFi.h>
#include "esp_timer.h"
#include "img_converters.h"
#include "Arduino.h"
#include "fb_gfx.h"
#include "soc/soc.h" //disable brownout problems
#include "soc/rtc_cntl_reg.h"  //disable brownout problems
#include "esp_http_server.h"
#include <HTTPClient.h>
#include <WiFiClient.h>

// AP credentials (no router needed)
const char* ap_ssid = "Rackunabiciklu";
const char* ap_password = "medica123";

// Display device IP (update this to match your display device)
const char* display_ip = "192.168.4.2";
const int display_port = 8080;

// Persistent connection to display
WiFiClient displayClient;
bool displayConnected = false;

#define PART_BOUNDARY "123456789000000000000987654321"

// AI-Thinker pinout (your standard module)
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

static const char* _STREAM_CONTENT_TYPE = "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char* _STREAM_BOUNDARY = "\r\n--" PART_BOUNDARY "\r\n";
static const char* _STREAM_PART = "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

httpd_handle_t stream_httpd = NULL;

static esp_err_t stream_handler(httpd_req_t* req) {
    camera_fb_t* fb = NULL;
    esp_err_t res = ESP_OK;
    size_t _jpg_buf_len = 0;
    uint8_t* _jpg_buf = NULL;
    char* part_buf[64];

    res = httpd_resp_set_type(req, _STREAM_CONTENT_TYPE);
    if (res != ESP_OK) {
        return res;
    }

    while (true) {
        fb = esp_camera_fb_get();
        if (!fb) {
            Serial.println("Camera capture failed");
            res = ESP_FAIL;
        }
        else {
            if (fb->width > 400) {
                if (fb->format != PIXFORMAT_JPEG) {
                    bool jpeg_converted = frame2jpg(fb, 80, &_jpg_buf, &_jpg_buf_len);
                    esp_camera_fb_return(fb);
                    fb = NULL;
                    if (!jpeg_converted) {
                        Serial.println("JPEG compression failed");
                        res = ESP_FAIL;
                    }
                }
                else {
                    _jpg_buf_len = fb->len;
                    _jpg_buf = fb->buf;
                }
            }
        }
        if (res == ESP_OK) {
            size_t hlen = snprintf((char*)part_buf, 64, _STREAM_PART, _jpg_buf_len);
            res = httpd_resp_send_chunk(req, (const char*)part_buf, hlen);
        }
        if (res == ESP_OK) {
            res = httpd_resp_send_chunk(req, (const char*)_jpg_buf, _jpg_buf_len);
        }
        if (res == ESP_OK) {
            res = httpd_resp_send_chunk(req, _STREAM_BOUNDARY, strlen(_STREAM_BOUNDARY));
        }
        if (fb) {
            esp_camera_fb_return(fb);
            fb = NULL;
            _jpg_buf = NULL;
        }
        else if (_jpg_buf) {
            free(_jpg_buf);
            _jpg_buf = NULL;
        }
        if (res != ESP_OK) {
            break;
        }
        //Serial.printf("MJPG: %uB\n",(uint32_t)(_jpg_buf_len));
    }
    return res;
}

void startCameraServer() {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;

    httpd_uri_t index_uri = {
      .uri = "/",
      .method = HTTP_GET,
      .handler = stream_handler,
      .user_ctx = NULL
    };

    Serial.printf("Starting web server on port: '%d'\n", config.server_port);
    if (httpd_start(&stream_httpd, &config) == ESP_OK) {
        httpd_register_uri_handler(stream_httpd, &index_uri);
    }
}

// Function to establish connection to display device
void connectToDisplay() {
    if (!displayConnected || !displayClient.connected()) {
        Serial.println("Attempting to connect to display device...");
        if (displayClient.connect(display_ip, display_port)) {
            displayConnected = true;
            Serial.println("Connected to display device");
        } else {
            displayConnected = false;
            Serial.println("Failed to connect to display device - will retry");
        }
    }
}

// Function to send captured image to display device
void sendImageToDisplay() {
    // Ensure we have a connection
    connectToDisplay();
    
    if (!displayConnected) {
        return;
    }
    
    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb) {
        Serial.println("Camera capture failed");
        return;
    }

    // Send image data
    size_t bytesWritten = displayClient.write(fb->buf, fb->len);
    displayClient.flush();
    Serial.printf("Sent %d bytes to display (expected: %d)\n", bytesWritten, fb->len);
    
    esp_camera_fb_return(fb);
}

void setup() {
    WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0); //disable brownout detector

    Serial.begin(115200);
    Serial.setDebugOutput(true);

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
    config.pin_sscb_sda = SIOD_GPIO_NUM;
    config.pin_sscb_scl = SIOC_GPIO_NUM;
    config.pin_pwdn = PWDN_GPIO_NUM;
    config.pin_reset = RESET_GPIO_NUM;
    config.xclk_freq_hz = 20000000;
    config.pixel_format = PIXFORMAT_JPEG;

    // Custom resolution for 480x320
    config.frame_size = FRAMESIZE_HVGA;  // 480x320 resolution
    config.jpeg_quality = 8;  // 10-63 (lower = better quality, larger files)
    config.fb_count = 2;

    // Camera init
    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK) {
        Serial.printf("Camera init failed with error 0x%x", err);
        return;
    }
    
    // Configure camera settings for higher contrast
    sensor_t *s = esp_camera_sensor_get();
    if (s != NULL) {
        s->set_contrast(s, 2);        // Increase contrast (range: -2 to +2)
        s->set_brightness(s, 0);       // Brightness (range: -2 to +2)
        s->set_saturation(s, 1);      // Saturation (range: -2 to +2)
        s->set_whitebal(s, 1);        // Auto white balance (0=off, 1=on)
        s->set_awb_gain(s, 1);        // Auto white balance gain (0=off, 1=on)
        s->set_wb_mode(s, 0);         // White balance mode (0=auto, 1=sunny, 2=cloudy, 3=office, 4=home)
        s->set_exposure_ctrl(s, 1);   // Auto exposure (0=off, 1=on)
        s->set_aec2(s, 0);            // Auto exposure control (0=off, 1=on)
        s->set_ae_level(s, 0);        // Auto exposure level (range: -2 to +2)
        s->set_aec_value(s, 300);     // Manual exposure value (0-1200)
        s->set_gain_ctrl(s, 1);       // Auto gain control (0=off, 1=on)
        s->set_agc_gain(s, 0);        // Auto gain control gain (0-30)
        s->set_gainceiling(s, (gainceiling_t)0); // Gain ceiling (0-6)
        s->set_bpc(s, 0);             // Black pixel correction (0=off, 1=on)
        s->set_wpc(s, 1);             // White pixel correction (0=off, 1=on)
        s->set_raw_gma(s, 1);         // Raw gamma (0=off, 1=on)
        s->set_lenc(s, 1);            // Lens correction (0=off, 1=on)
        s->set_hmirror(s, 0);         // Horizontal mirror (0=off, 1=on)
        s->set_vflip(s, 0);           // Vertical flip (0=off, 1=on)
        s->set_dcw(s, 1);             // Downsize enable (0=off, 1=on)
        s->set_colorbar(s, 0);        // Color bar test pattern (0=off, 1=on)
        
        Serial.println("Camera settings configured for higher contrast");
    }

    // WiFi AP setup
    WiFi.softAP(ap_ssid, ap_password);
    Serial.print("AP IP address: ");
    Serial.println(WiFi.softAPIP());  // 192.168.4.1

    Serial.print("Camera Stream Ready! Go to: http://");
    Serial.print(WiFi.softAPIP());
    Serial.println("/ (or /stream if you add a separate endpoint)");

    // Start streaming web server
    startCameraServer();
}

void loop() {
    // Send image to display every 100ms
    static unsigned long lastSend = 0;
    static unsigned long lastRetry = 0;
    
    if (millis() - lastSend > 100) {
        sendImageToDisplay();
        lastSend = millis();
    }
    
    // Retry connection every 5 seconds if not connected
    if (!displayConnected && millis() - lastRetry > 5000) {
        connectToDisplay();
        lastRetry = millis();
    }
}