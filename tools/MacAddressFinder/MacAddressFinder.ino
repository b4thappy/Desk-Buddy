// Flash this to the NodeMCU ESP-32S (the Desk Buddy), then open
// Serial Monitor at 115200 baud.
#include <WiFi.h>
#include <esp_wifi.h>

void setup() {
  Serial.begin(115200);
  delay(1000);
  WiFi.mode(WIFI_STA);  // ESP-NOW will use the station interface
}

void loop() {
  uint8_t mac[6];
  if (esp_wifi_get_mac(WIFI_IF_STA, mac) == ESP_OK) {
    Serial.printf("Desk Buddy MAC: %02X:%02X:%02X:%02X:%02X:%02X\n",
                  mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  } else {
    Serial.println("Could not read the MAC address");
  }
  delay(2000);  // repeat, so you can't miss it
}
