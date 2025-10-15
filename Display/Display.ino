/*
 Name:		Display.ino
 Created:	10/13/2025 11:01:17 PM
 Author:	Vladivarius
*/

#include "src/config.h"
#include <JPEGDEC.h>
#include <TFT_eSPI.h>  // Hardware-specific library
#include <WiFi.h>
#include <WiFiServer.h>
#include <WiFiClient.h>

TFT_eSPI tft = TFT_eSPI();  // Invoke TFT library
JPEGDEC jpeg;               // Invoke JPEGDEC library

// WiFi credentials to connect to camera AP
const char* ssid = "Rackunabiciklu";
const char* password = "medica123";

// Server to receive images from camera
WiFiServer server(8080);
WiFiClient client;

// Buffer for received image data
uint8_t* imageBuffer = nullptr;
size_t imageBufferSize = 0;
size_t receivedBytes = 0;
size_t expectedBytes = 0;
unsigned long lastDataTime = 0;
const unsigned long TIMEOUT_MS = 5000; // 5 second timeout
const size_t MAX_IMAGE_SIZE = 100000; // 100KB max image size
bool imageComplete = false;
bool waitingForNewImage = true;
bool receivingSize = true;

// Include your embedded JPEG header
#include "jpg.h"

// Draw callback: Renders each decoded block directly to the TFT (RGB565 format)
int JPEGDrawFunction(JPEGDRAW* pDraw) {
    // Clip if drawing off-screen (optional, for safety)
    if (pDraw->y + pDraw->iHeight > tft.height() || pDraw->x + pDraw->iWidth > tft.width()) {
        return 0;  // Skip block if out of bounds
    }

    tft.startWrite();
    tft.setAddrWindow(pDraw->x, pDraw->y, pDraw->iWidth, pDraw->iHeight);
    tft.pushColors((uint16_t*)pDraw->pPixels, pDraw->iWidth * pDraw->iHeight, true);  // true = swap bytes for RGB565
    tft.endWrite();
    return 1;
}

// Function to display received image from camera
void displayReceivedImage() {
    if (imageBuffer && receivedBytes > 0) {
        Serial.printf("Displaying received image: %d bytes\n", receivedBytes);
        
        // Check for JPEG header (0xFFD8)
        if (imageBuffer[0] == 0xFF && imageBuffer[1] == 0xD8) {
            Serial.println("Valid JPEG header found");
        } else {
            Serial.println("Invalid JPEG header");
            return;
        }
        
        // Decode and display the received JPEG directly (no screen clear)
        if (jpeg.openRAM(imageBuffer, receivedBytes, JPEGDrawFunction)) {
            Serial.printf("Opened received JPEG: %d x %d pixels\n", jpeg.getWidth(), jpeg.getHeight());
            
            // Decode with scaling to fit display
            if (jpeg.decode(0, 0, 0)) {
                Serial.println("Decoded and displayed received image successfully!");
            } else {
                Serial.printf("Decode failed with error %d\n", jpeg.getLastError());
            }
            
            jpeg.close();
        } else {
            Serial.printf("Failed to open received JPEG with error %d\n", jpeg.getLastError());
        }
    } else {
        Serial.println("No valid image data to display");
    }
}

void setup() {
    Serial.begin(115200);
    Serial.println("\n\nDisplay with WiFi Camera");

    // Initialize TFT
    tft.init();
    tft.setRotation(1);  // Adjust rotation (0-3) for your display orientation
    tft.fillScreen(TFT_BLACK);
    tft.setSwapBytes(true);  // Swap byte order for RGB565

    // Set pixel type (default is RGB565_LITTLE_ENDIAN, matches TFT_eSPI)
    jpeg.setPixelType(RGB565_LITTLE_ENDIAN);

    // Display initial embedded image
    tft.fillScreen(TFT_NAVY);
    if (jpeg.openFLASH((uint8_t*)jpg_vlada, jpg_vlada_len, JPEGDrawFunction)) {
        Serial.printf("Opened embedded JPEG: %d x %d pixels\n", jpeg.getWidth(), jpeg.getHeight());
        if (jpeg.decode(0, 0, JPEG_SCALE_HALF)) {
            Serial.println("Decoded and drawn successfully!");
        }
        jpeg.close();
    }

    // Initialize WiFi
    WiFi.begin(ssid, password);
    Serial.print("Connecting to WiFi");
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
    }
    Serial.println();
    Serial.print("Connected to WiFi. IP address: ");
    Serial.println(WiFi.localIP());

    // Start server to receive images
    server.begin();
    Serial.println("Server started on port 8080");

}

void loop() {
    // Check WiFi connection and reconnect if needed
    if (WiFi.status() != WL_CONNECTED) {
        static unsigned long lastWiFiCheck = 0;
        static unsigned long lastDisplayUpdate = 0;
        
        if (millis() - lastWiFiCheck > 5000) { // Check every 5 seconds
            Serial.println("WiFi disconnected, attempting to reconnect...");
            WiFi.begin(ssid, password);
            lastWiFiCheck = millis();
        }
        
        // Display WiFi status on screen
        if (millis() - lastDisplayUpdate > 2000) { // Update every 2 seconds
            tft.fillScreen(TFT_BLACK);
            tft.setTextColor(TFT_RED);
            tft.setTextSize(2);
            tft.setCursor(50, 100);
            tft.println("WiFi");
            tft.setCursor(50, 130);
            tft.println("Disconnected");
            tft.setCursor(50, 160);
            tft.println("Reconnecting...");
            lastDisplayUpdate = millis();
        }
        
        return; // Don't process anything else if WiFi is disconnected
    }
    
    // WiFi is connected, show success message briefly
    static bool wifiReconnected = false;
    if (!wifiReconnected) {
        tft.fillScreen(TFT_BLACK);
        tft.setTextColor(TFT_GREEN);
        tft.setTextSize(2);
        tft.setCursor(50, 100);
        tft.println("WiFi");
        tft.setCursor(50, 130);
        tft.println("Connected!");
        delay(1000); // Show for 1 second
        wifiReconnected = true;
    }
    
    // Check for incoming client connections
    if (!client || !client.connected()) {
        client = server.available();
        if (client) {
            Serial.println("New client connected");
            receivedBytes = 0;
            imageComplete = false;
            waitingForNewImage = true;
            wifiReconnected = false; // Reset for next WiFi reconnection
            lastDataTime = millis();
            if (imageBuffer) {
                free(imageBuffer);
                imageBuffer = nullptr;
                imageBufferSize = 0;
            }
        } else {
            // No client connected, show status and display waiting message
            static unsigned long lastStatusTime = 0;
            if (millis() - lastStatusTime > 5000) { // Every 5 seconds
                Serial.println("Waiting for camera connection...");
                lastStatusTime = millis();
                
                // Display waiting message on screen
                tft.fillScreen(TFT_BLACK);
                tft.setTextColor(TFT_WHITE);
                tft.setTextSize(2);
                tft.setCursor(50, 100);
                tft.println("Waiting for");
                tft.setCursor(50, 130);
                tft.println("Camera...");
            }
        }
    } else {
        // Receive image data
        if (client.available() && !imageComplete) {
            size_t availableBytes = client.available();
            
            // Check if we would exceed max image size
            if (receivedBytes + availableBytes > MAX_IMAGE_SIZE) {
                Serial.println("Image too large, discarding");
                client.stop();
                return;
            }
            
            // Allocate or reallocate buffer if needed
            if (!imageBuffer) {
                imageBuffer = (uint8_t*)malloc(availableBytes);
                imageBufferSize = availableBytes;
            } else if (receivedBytes + availableBytes > imageBufferSize) {
                imageBuffer = (uint8_t*)realloc(imageBuffer, receivedBytes + availableBytes);
                imageBufferSize = receivedBytes + availableBytes;
            }
            
            // Read data into buffer
            size_t bytesRead = client.read(imageBuffer + receivedBytes, availableBytes);
            receivedBytes += bytesRead;
            lastDataTime = millis(); // Update last data time
            
            Serial.printf("Received %d bytes, total: %d\n", bytesRead, receivedBytes);
            
            // Check for JPEG end marker (0xFFD9) to detect complete image
            if (receivedBytes >= 2) {
                uint8_t* data = imageBuffer + receivedBytes - 2;
                if (data[0] == 0xFF && data[1] == 0xD9) {
                    Serial.println("JPEG end marker detected - image complete");
                    imageComplete = true;
                }
            }
            
            // Also check if we've received enough data and no new data for a while
            if (receivedBytes > 1000 && millis() - lastDataTime > 100) {
                Serial.println("Timeout-based image completion");
                imageComplete = true;
            }
        }
        
        // Check for timeout or client disconnection
        if (!client.connected() || (millis() - lastDataTime > TIMEOUT_MS)) {
            if (!client.connected()) {
                Serial.println("Client disconnected");
            } else {
                Serial.println("Timeout waiting for data");
            }
            
            if (receivedBytes > 0 && !imageComplete) {
                Serial.printf("Received complete image: %d bytes\n", receivedBytes);
                displayReceivedImage();
                imageComplete = true;
            }
            client.stop();
        }
        
        // Process and display image when complete
        if (imageComplete) {
            Serial.printf("Processing complete image: %d bytes\n", receivedBytes);
            displayReceivedImage();
            
            // Reset for next image
            receivedBytes = 0;
            imageComplete = false;
            if (imageBuffer) {
                free(imageBuffer);
                imageBuffer = nullptr;
                imageBufferSize = 0;
            }
        }
    }
    
    delay(1);
}