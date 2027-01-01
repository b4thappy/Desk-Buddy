// Desk Buddy remote: ESP32-2432S028R ("Cheap Yellow Display")
// Board: ESP32 Dev Module, Flash Mode DIO, Flash Frequency 40MHz.
// ESP32 core 3.3.x. Libraries: TFT_eSPI (with our User_Setup.h),
// XPT2046_Touchscreen.

#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_now.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <XPT2046_Touchscreen.h>

#if ESP_ARDUINO_VERSION < ESP_ARDUINO_VERSION_VAL(3, 3, 0) || ESP_ARDUINO_VERSION_MAJOR >= 4
#error "Install esp32 by Espressif Systems version 3.3.x in Boards Manager"
#endif

// CHANGE THIS to your Desk Buddy's MAC address (see tools/MacAddressFinder)
const uint8_t BUDDY_MAC[6] = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF};

// Touch calibration (raw values). If an axis is mirrored, swap its MIN and MAX.
const int TOUCH_X_MIN = 200, TOUCH_X_MAX = 3700;
const int TOUCH_Y_MIN = 240, TOUCH_Y_MAX = 3800;

// Touch pins
#define TOUCH_IRQ  36
#define TOUCH_MOSI 32
#define TOUCH_MISO 39
#define TOUCH_CLK  25
#define TOUCH_CS   33

// ---------------- Protocol (must match the receiver) ----------------
constexpr uint8_t WIFI_CHANNEL = 1;
constexpr uint8_t PACKET_MAGIC = 0xDB;
constexpr size_t  CHUNK_SIZE   = 128;
constexpr uint8_t CHUNK_COUNT  = 8;

enum PacketType : uint8_t { PKT_FACE = 1, PKT_IDLE = 2, PKT_BITMAP = 3 };
enum FaceId : uint8_t {
  FACE_DEFAULT, FACE_HAPPY, FACE_ANGRY, FACE_SAD,
  FACE_SURPRISED, FACE_SLEEPY, FACE_LOVE, FACE_COUNT
};

struct __attribute__((packed)) BuddyPacket {
  uint8_t  magic;
  uint8_t  type;
  uint8_t  value;
  uint8_t  chunkIndex;
  uint16_t imageId;
  uint8_t  data[CHUNK_SIZE];
};
static_assert(sizeof(BuddyPacket) <= 250, "Packet too big for ESP-NOW");

// ---------------- UI layout (320x240 landscape) ----------------
struct Button { int16_t x, y, w, h; const char *label; };

const Button TAB_FACES = {  0, 0, 160, 32, "Faces & Settings"};
const Button TAB_DRAW  = {160, 0, 160, 32, "Draw Face"};

const Button FACE_BUTTONS[FACE_COUNT] = {
  {  4,  38,  75, 60, "Default"},
  { 83,  38,  75, 60, "Happy"},
  {162,  38,  75, 60, "Angry"},
  {241,  38,  75, 60, "Sad"},
  {  4, 104,  75, 60, "Surprised"},
  { 83, 104,  75, 60, "Sleepy"},
  {162, 104, 154, 60, "Love"},
};
const Button IDLE_BUTTON = {4, 170, 312, 48, ""};

const int CANVAS_X = 32, CANVAS_Y = 40, SCALE = 2;   // 256 x 128 on screen
const Button BTN_DRAW  = {  4, 174, 75, 44, "Draw"};
const Button BTN_ERASE = { 83, 174, 75, 44, "Erase"};
const Button BTN_CLEAR = {162, 174, 75, 44, "Clear"};
const Button BTN_SEND  = {241, 174, 75, 44, "Send"};

// ---------------- State ----------------
TFT_eSPI tft = TFT_eSPI();
SPIClass touchSPI(VSPI);
XPT2046_Touchscreen touch(TOUCH_CS, TOUCH_IRQ);

uint8_t canvas[1024];      // 128x64, 1 bit per pixel, MSB first
int  activeTab    = 0;     // 0 = faces, 1 = draw
int  selectedFace = FACE_DEFAULT;
bool idleOn       = true;
bool eraseMode    = false;
uint16_t imageId  = 0;

volatile bool sendDone = false;
volatile bool sendOk   = false;

// ---------------- ESP-NOW ----------------
void onSent(const wifi_tx_info_t *info, esp_now_send_status_t status) {
  sendOk = (status == ESP_NOW_SEND_SUCCESS);
  sendDone = true;
}

// Sends one packet and waits for the Buddy to acknowledge it (3 tries).
bool sendPacket(const BuddyPacket &p) {
  for (int attempt = 0; attempt < 3; attempt++) {
    sendDone = false;
    if (esp_now_send(BUDDY_MAC, (const uint8_t *)&p, sizeof(p)) == ESP_OK) {
      uint32_t start = millis();
      while (!sendDone && millis() - start < 100) delay(1);
      if (sendDone && sendOk) return true;
    }
    delay(10);
  }
  return false;
}

bool sendCommand(PacketType type, uint8_t value) {
  BuddyPacket p = {};
  p.magic = PACKET_MAGIC;
  p.type  = type;
  p.value = value;
  return sendPacket(p);
}

bool sendDrawing() {
  BuddyPacket p = {};
  p.magic   = PACKET_MAGIC;
  p.type    = PKT_BITMAP;
  p.imageId = ++imageId;
  for (uint8_t i = 0; i < CHUNK_COUNT; i++) {
    p.chunkIndex = i;
    memcpy(p.data, canvas + i * CHUNK_SIZE, CHUNK_SIZE);
    if (!sendPacket(p)) return false;
    delay(5);
  }
  return true;
}

// ---------------- Screen drawing ----------------
bool inside(const Button &b, int x, int y) {
  return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h;
}

void drawButton(const Button &b, const char *label, uint16_t fill, uint16_t text) {
  tft.fillRoundRect(b.x, b.y, b.w, b.h, 6, fill);
  tft.drawRoundRect(b.x, b.y, b.w, b.h, 6, TFT_WHITE);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(text, fill);
  tft.drawString(label, b.x + b.w / 2, b.y + b.h / 2, 2);
}

void showStatus(const char *msg, uint16_t colour) {
  tft.fillRect(0, 222, 320, 18, TFT_BLACK);
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(colour, TFT_BLACK);
  tft.drawString(msg, 160, 231, 2);
}

void report(bool ok) {
  if (ok) showStatus("Sent", TFT_GREEN);
  else    showStatus("No reply - is the Buddy powered on?", TFT_RED);
}

void drawTabs() {
  drawButton(TAB_FACES, TAB_FACES.label, activeTab == 0 ? TFT_BLUE : TFT_DARKGREY, TFT_WHITE);
  drawButton(TAB_DRAW,  TAB_DRAW.label,  activeTab == 1 ? TFT_BLUE : TFT_DARKGREY, TFT_WHITE);
}

void drawFaceButtons() {
  for (int i = 0; i < FACE_COUNT; i++) {
    bool sel = (i == selectedFace);
    drawButton(FACE_BUTTONS[i], FACE_BUTTONS[i].label,
               sel ? TFT_YELLOW : TFT_NAVY, sel ? TFT_BLACK : TFT_WHITE);
  }
}

void drawIdleButton() {
  drawButton(IDLE_BUTTON,
             idleOn ? "Idle Eye Movement: ON" : "Idle Eye Movement: OFF",
             idleOn ? TFT_DARKGREEN : TFT_MAROON, TFT_WHITE);
}

void drawToolButtons() {
  drawButton(BTN_DRAW,  "Draw",  eraseMode ? TFT_NAVY : TFT_YELLOW,
                                 eraseMode ? TFT_WHITE : TFT_BLACK);
  drawButton(BTN_ERASE, "Erase", eraseMode ? TFT_YELLOW : TFT_NAVY,
                                 eraseMode ? TFT_BLACK : TFT_WHITE);
  drawButton(BTN_CLEAR, "Clear", TFT_MAROON, TFT_WHITE);
  drawButton(BTN_SEND,  "Send",  TFT_DARKGREEN, TFT_WHITE);
}

bool getPixel(int x, int y) {
  return canvas[y * 16 + x / 8] & (0x80 >> (x & 7));
}

void setPixel(int x, int y, bool on) {
  if (x < 0 || x >= 128 || y < 0 || y >= 64) return;
  if (getPixel(x, y) == on) return;
  if (on) canvas[y * 16 + x / 8] |=  (0x80 >> (x & 7));
  else    canvas[y * 16 + x / 8] &= ~(0x80 >> (x & 7));
  tft.fillRect(CANVAS_X + x * SCALE, CANVAS_Y + y * SCALE, SCALE, SCALE,
               on ? TFT_WHITE : TFT_BLACK);
}

void redrawCanvas() {
  tft.drawRect(CANVAS_X - 1, CANVAS_Y - 1, 128 * SCALE + 2, 64 * SCALE + 2, TFT_CYAN);
  tft.fillRect(CANVAS_X, CANVAS_Y, 128 * SCALE, 64 * SCALE, TFT_BLACK);
  for (int y = 0; y < 64; y++)
    for (int x = 0; x < 128; x++)
      if (getPixel(x, y))
        tft.fillRect(CANVAS_X + x * SCALE, CANVAS_Y + y * SCALE, SCALE, SCALE, TFT_WHITE);
}

void drawScreen() {
  tft.fillScreen(TFT_BLACK);
  drawTabs();
  if (activeTab == 0) {
    drawFaceButtons();
    drawIdleButton();
  } else {
    redrawCanvas();
    drawToolButtons();
  }
}

// ---------------- Painting ----------------
void stamp(int cx, int cy) {
  int size = eraseMode ? 6 : 2;   // brush width in OLED pixels
  for (int dy = 0; dy < size; dy++)
    for (int dx = 0; dx < size; dx++)
      setPixel(cx - size / 2 + dx, cy - size / 2 + dy, !eraseMode);
}

// Joins two touch samples so fast strokes have no gaps
void stroke(int x0, int y0, int x1, int y1) {
  int steps = max(abs(x1 - x0), abs(y1 - y0));
  for (int i = 0; i <= steps; i++) {
    int x = steps ? x0 + (x1 - x0) * i / steps : x1;
    int y = steps ? y0 + (y1 - y0) * i / steps : y1;
    stamp(x, y);
  }
}

// ---------------- Touch handling ----------------
void onTap(int x, int y) {
  if (inside(TAB_FACES, x, y) && activeTab != 0) { activeTab = 0; drawScreen(); return; }
  if (inside(TAB_DRAW,  x, y) && activeTab != 1) { activeTab = 1; drawScreen(); return; }

  if (activeTab == 0) {
    for (int i = 0; i < FACE_COUNT; i++) {
      if (inside(FACE_BUTTONS[i], x, y)) {
        bool ok = sendCommand(PKT_FACE, i);
        if (ok) { selectedFace = i; drawFaceButtons(); }
        report(ok);
        return;
      }
    }
    if (inside(IDLE_BUTTON, x, y)) {
      bool ok = sendCommand(PKT_IDLE, idleOn ? 0 : 1);
      if (ok) { idleOn = !idleOn; drawIdleButton(); }
      report(ok);
    }
  } else {
    if      (inside(BTN_DRAW, x, y))  { eraseMode = false; drawToolButtons(); }
    else if (inside(BTN_ERASE, x, y)) { eraseMode = true;  drawToolButtons(); }
    else if (inside(BTN_CLEAR, x, y)) {
      memset(canvas, 0, sizeof(canvas));
      redrawCanvas();
      showStatus("Cleared", TFT_WHITE);
    }
    else if (inside(BTN_SEND, x, y)) {
      showStatus("Sending...", TFT_WHITE);
      report(sendDrawing());
    }
  }
}

void handleTouch() {
  static bool down = false;
  static uint32_t lastSeen = 0;
  static int lastX = -1, lastY = -1;   // previous canvas point

  if (touch.touched()) {
    TS_Point raw = touch.getPoint();
    int x = constrain(map(raw.x, TOUCH_X_MIN, TOUCH_X_MAX, 0, 319), 0, 319);
    int y = constrain(map(raw.y, TOUCH_Y_MIN, TOUCH_Y_MAX, 0, 239), 0, 239);
    lastSeen = millis();

    bool firstContact = !down;
    down = true;
    if (firstContact) {
      Serial.printf("Touch raw %d,%d -> screen %d,%d\n", raw.x, raw.y, x, y);
    }

    bool onCanvas = activeTab == 1 &&
                    x >= CANVAS_X && x < CANVAS_X + 128 * SCALE &&
                    y >= CANVAS_Y && y < CANVAS_Y + 64 * SCALE;
    if (onCanvas) {
      int px = (x - CANVAS_X) / SCALE;
      int py = (y - CANVAS_Y) / SCALE;
      if (lastX < 0) stamp(px, py);
      else           stroke(lastX, lastY, px, py);
      lastX = px;
      lastY = py;
    } else {
      lastX = lastY = -1;
      if (firstContact) onTap(x, y);
    }
  } else if (down && millis() - lastSeen > 60) {  // debounced release
    down = false;
    lastX = lastY = -1;
  }
}

// ---------------- Setup / loop ----------------
void setup() {
  Serial.begin(115200);

  tft.init();
  tft.setRotation(1);

  touchSPI.begin(TOUCH_CLK, TOUCH_MISO, TOUCH_MOSI, TOUCH_CS);
  touch.begin(touchSPI);
  touch.setRotation(1);

  drawScreen();

  WiFi.mode(WIFI_STA);
  esp_wifi_set_channel(WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);

  if (esp_now_init() != ESP_OK) {
    showStatus("ESP-NOW failed to start", TFT_RED);
    while (true) delay(1000);
  }
  esp_now_register_send_cb(onSent);

  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, BUDDY_MAC, 6);
  peer.channel = WIFI_CHANNEL;
  peer.ifidx   = WIFI_IF_STA;
  peer.encrypt = false;
  if (esp_now_add_peer(&peer) != ESP_OK) {
    showStatus("Could not add the Buddy", TFT_RED);
    while (true) delay(1000);
  }

  imageId = (uint16_t)esp_random();

  // Match the Buddy to the toggle shown on screen
  if (sendCommand(PKT_IDLE, 1)) showStatus("Buddy connected", TFT_GREEN);
  else                          showStatus("Buddy not found yet", TFT_ORANGE);
}

void loop() {
  handleTouch();
  delay(10);
}
