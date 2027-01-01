// Desk Buddy receiver: NodeMCU ESP-32S + 128x64 SSD1306 I2C OLED
// Wiring: VCC->3V3, GND->GND, SCL->GPIO22, SDA->GPIO21
// Board: NodeMCU-32S, Flash Frequency 40MHz. ESP32 core 3.3.x.

#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_now.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#if ESP_ARDUINO_VERSION < ESP_ARDUINO_VERSION_VAL(3, 3, 0) || ESP_ARDUINO_VERSION_MAJOR >= 4
#error "Install esp32 by Espressif Systems version 3.3.x in Boards Manager"
#endif

// ---------------- Protocol (must match the CYD sketch) ----------------
constexpr uint8_t  WIFI_CHANNEL   = 1;
constexpr uint8_t  PACKET_MAGIC   = 0xDB;
constexpr size_t   CHUNK_SIZE     = 128;
constexpr uint8_t  CHUNK_COUNT    = 8;       // 8 x 128 = 1024 bytes

enum PacketType : uint8_t { PKT_FACE = 1, PKT_IDLE = 2, PKT_BITMAP = 3 };
enum FaceId : uint8_t {
  FACE_DEFAULT, FACE_HAPPY, FACE_ANGRY, FACE_SAD,
  FACE_SURPRISED, FACE_SLEEPY, FACE_LOVE, FACE_COUNT
};

struct __attribute__((packed)) BuddyPacket {
  uint8_t  magic;
  uint8_t  type;              // PacketType
  uint8_t  value;             // face id, or idle on/off
  uint8_t  chunkIndex;        // 0..7 (bitmap only)
  uint16_t imageId;           // same for all chunks of one drawing
  uint8_t  data[CHUNK_SIZE];  // bitmap only
};
static_assert(sizeof(BuddyPacket) <= 250, "Packet too big for ESP-NOW");

// ---------------- State ----------------
Adafruit_SSD1306 display(128, 64, &Wire, -1, 400000, 400000);
QueueHandle_t packetQueue;

uint8_t  incomingImage[1024];
uint8_t  customImage[1024];
uint16_t incomingId   = 0;
uint8_t  receivedMask = 0;

bool   showCustom        = false;
bool   idleMotionEnabled = true;
FaceId currentFace       = FACE_DEFAULT;

struct Eye { float w, h; };
Eye   leftEye  = {30, 30};
Eye   rightEye = {34, 36};   // right eye slightly larger
float gazeX = 0, gazeY = 0;
float gazeTargetX = 0, gazeTargetY = 0;

uint32_t nextGlance = 0, nextBlink = 2000, nextSquint = 7000;
uint32_t blinkStart = 0, squintUntil = 0;
bool     blinking = false;

const int LEFT_X = 42, RIGHT_X = 86, EYE_Y = 40;  // keeps eyes below row 16
const uint32_t BLINK_MS = 180;

// ---------------- ESP-NOW ----------------
// Runs in the WiFi task, so only copy the packet and return.
void onReceive(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len != (int)sizeof(BuddyPacket) || data[0] != PACKET_MAGIC) return;
  xQueueSend(packetQueue, data, 0);
}

void handlePacket(const BuddyPacket &p) {
  switch (p.type) {
    case PKT_FACE:
      if (p.value < FACE_COUNT) {
        currentFace = (FaceId)p.value;
        showCustom = false;
        Serial.printf("Face %u\n", p.value);
      }
      break;

    case PKT_IDLE:
      idleMotionEnabled = (p.value != 0);
      if (!idleMotionEnabled) {
        gazeTargetX = gazeTargetY = 0;
        squintUntil = 0;
      }
      Serial.printf("Idle movement %s\n", idleMotionEnabled ? "ON" : "OFF");
      break;

    case PKT_BITMAP:
      if (p.chunkIndex >= CHUNK_COUNT) return;
      if (p.chunkIndex == 0 || p.imageId != incomingId) {
        incomingId = p.imageId;
        receivedMask = 0;
      }
      memcpy(incomingImage + p.chunkIndex * CHUNK_SIZE, p.data, CHUNK_SIZE);
      receivedMask |= (1 << p.chunkIndex);
      if (receivedMask == 0xFF) {       // all 8 chunks arrived
        memcpy(customImage, incomingImage, sizeof(customImage));
        showCustom = true;
        receivedMask = 0;
        Serial.println("Drawing received");
      }
      break;
  }
}

// ---------------- Animation ----------------
float ease(float current, float target) {
  return current + (target - current) * 0.3f;
}

void updateAnimation(uint32_t now) {
  // Blink (happens even when idle movement is off)
  if (!blinking && now >= nextBlink) {
    blinking = true;
    blinkStart = now;
  }
  if (blinking && now - blinkStart >= BLINK_MS) {
    blinking = false;
    nextBlink = now + random(2500, 6000);
  }

  if (idleMotionEnabled) {
    if (now >= nextGlance) {
      if (random(100) < 35) {
        gazeTargetX = gazeTargetY = 0;
      } else {
        gazeTargetX = random(-12, 13);
        gazeTargetY = random(-6, 7);
      }
      nextGlance = now + random(1200, 3500);
    }
    if (now >= nextSquint) {
      squintUntil = now + 900;
      nextSquint = now + random(7000, 14000);
    }
  }

  // Target size for the current expression
  Eye l = {30, 30}, r = {34, 36};
  switch (currentFace) {
    case FACE_HAPPY:     l = {30, 30}; r = {34, 34}; break;
    case FACE_ANGRY:     l = {32, 26}; r = {34, 28}; break;
    case FACE_SAD:       l = {28, 26}; r = {32, 30}; break;
    case FACE_SURPRISED: l = {32, 38}; r = {36, 42}; break;
    case FACE_SLEEPY:    l = {32, 10}; r = {34, 12}; break;
    default: break;
  }
  if (now < squintUntil && currentFace == FACE_DEFAULT) {
    l.h *= 0.55f;
    r.h *= 0.55f;
  }

  leftEye.w  = ease(leftEye.w,  l.w);
  leftEye.h  = ease(leftEye.h,  l.h);
  rightEye.w = ease(rightEye.w, r.w);
  rightEye.h = ease(rightEye.h, r.h);
  gazeX = ease(gazeX, gazeTargetX);
  gazeY = ease(gazeY, gazeTargetY);
}

// 1.0 = fully open, 0.0 = closed
float blinkOpenness(uint32_t now) {
  if (!blinking) return 1.0f;
  float t = (now - blinkStart) / (float)BLINK_MS;
  return constrain(fabsf(t * 2.0f - 1.0f), 0.0f, 1.0f);
}

// ---------------- Drawing ----------------
void drawHeart(int cx, int cy, int s) {
  display.fillCircle(cx - s / 2, cy - s / 4, s / 2 + 1, SSD1306_WHITE);
  display.fillCircle(cx + s / 2, cy - s / 4, s / 2 + 1, SSD1306_WHITE);
  display.fillTriangle(cx - s - 1, cy - s / 4 + 2,
                       cx + s + 1, cy - s / 4 + 2,
                       cx, cy + s, SSD1306_WHITE);
}

void drawEye(int cx, int cy, const Eye &eye, float openness, bool isLeft) {
  int w = (int)(eye.w + 0.5f);
  int h = max(3, (int)(eye.h * openness + 0.5f));
  int x = cx - w / 2;
  int y = cy - h / 2;
  int radius = (currentFace == FACE_SURPRISED) ? min(w, h) / 2
                                               : min(8, min(w, h) / 2);

  display.fillRoundRect(x, y, w, h, radius, SSD1306_WHITE);
  if (h < 12) return;  // mid-blink or sleepy: just a bar

  switch (currentFace) {
    case FACE_HAPPY: {  // carve an arc out of the bottom
      int r = w * 7 / 10;
      display.fillCircle(cx, y + h + r / 7, r, SSD1306_BLACK);
      break;
    }
    case FACE_ANGRY:    // lids slope down toward the nose
      if (isLeft)
        display.fillTriangle(x, y - 1, x + w, y - 1, x + w, y + h / 2, SSD1306_BLACK);
      else
        display.fillTriangle(x, y - 1, x + w, y - 1, x, y + h / 2, SSD1306_BLACK);
      break;
    case FACE_SAD:      // lids slope down toward the outside
      if (isLeft)
        display.fillTriangle(x, y - 1, x + w, y - 1, x, y + h / 2, SSD1306_BLACK);
      else
        display.fillTriangle(x, y - 1, x + w, y - 1, x + w, y + h / 2, SSD1306_BLACK);
      break;
    default:
      break;
  }
}

void drawZ(int x, int y, int s) {
  display.drawLine(x, y, x + s, y, SSD1306_WHITE);
  display.drawLine(x + s, y, x, y + s, SSD1306_WHITE);
  display.drawLine(x, y + s, x + s, y + s, SSD1306_WHITE);
}

void render(uint32_t now) {
  display.clearDisplay();

  if (showCustom) {
    display.drawBitmap(0, 0, customImage, 128, 64, SSD1306_WHITE);
  } else {
    int gx = (int)gazeX, gy = (int)gazeY;
    // Keep tall eyes between row 16 and row 63 while glancing
    int maxGy = max(0, 24 - (int)(rightEye.h / 2));
    gy = constrain(gy, -maxGy, maxGy);

    if (currentFace == FACE_LOVE) {
      float pulse = idleMotionEnabled ? 1.0f + 0.08f * sinf(now / 150.0f) : 1.0f;
      drawHeart(LEFT_X + gx,  EYE_Y + gy, (int)(14 * pulse));
      drawHeart(RIGHT_X + gx, EYE_Y + gy, (int)(16 * pulse));
    } else {
      float open = blinkOpenness(now);
      drawEye(LEFT_X + gx,  EYE_Y + gy, leftEye,  open, true);
      drawEye(RIGHT_X + gx, EYE_Y + gy, rightEye, open, false);
      if (currentFace == FACE_SLEEPY) {
        int bob = idleMotionEnabled ? (now / 500) % 3 : 0;
        drawZ(104, 18 - bob, 6);
        drawZ(115, 6 - bob, 9);
      }
    }
  }
  display.display();
}

// ---------------- Setup / loop ----------------
void setup() {
  Serial.begin(115200);
  delay(500);

  Wire.begin(21, 22);
  Wire.beginTransmission(0x3C);
  if (Wire.endTransmission() != 0) Serial.println("No OLED at 0x3C, check wiring");
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) Serial.println("OLED setup failed");
  display.clearDisplay();
  display.display();

  packetQueue = xQueueCreate(16, sizeof(BuddyPacket));

  WiFi.mode(WIFI_STA);
  esp_wifi_set_channel(WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);
  uint8_t mac[6];
  esp_wifi_get_mac(WIFI_IF_STA, mac);
  Serial.printf("My MAC: %02X:%02X:%02X:%02X:%02X:%02X\n",
                mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

  if (packetQueue == nullptr || esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW failed to start, restarting");
    delay(2000);
    ESP.restart();
  }
  esp_now_register_recv_cb(onReceive);
  randomSeed(esp_random());
  Serial.println("Desk Buddy ready");
}

void loop() {
  static BuddyPacket packet;
  static uint32_t lastFrame = 0;

  while (xQueueReceive(packetQueue, &packet, 0) == pdTRUE) handlePacket(packet);

  uint32_t now = millis();
  if (now - lastFrame >= 33) {   // about 30 frames per second
    lastFrame = now;
    updateAnimation(now);
    render(now);
  }
}
