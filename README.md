# Desk Buddy

A tiny desk robot face with a wireless touchscreen remote. An ESP32 shows animated eyes on a small OLED, and a "Cheap Yellow Display" (CYD) controls it over ESP-NOW. No Wi-Fi router needed.

![Approximate preview of the seven faces](docs/faces.png)

*Computer-drawn preview of the faces, not a photo.*

## Features

- Seven faces: Default, Happy, Angry, Sad, Surprised, Sleepy and Love
- Smooth blinking, squinting and glancing
- Idle eye movement can be switched on or off from the remote
- Draw your own face on the touchscreen and send it to the Buddy

## Hardware

| Part | Role |
|---|---|
| NodeMCU ESP-32S | Desk Buddy (receiver) |
| 0.96" 128x64 I2C OLED (SSD1306) | The face |
| ESP32-2432S028R (CYD), 2.8" touchscreen | Remote (transmitter) |
| 4 female-to-female jumper wires, USB data cable | Wiring and uploading |

## Wiring

The CYD needs no wiring. Connect the OLED to the NodeMCU:

| OLED | NodeMCU |
|---|---|
| VCC | 3V3 |
| GND | GND |
| SCL | GPIO 22 |
| SDA | GPIO 21 |

## Project layout

```
desk-buddy/
├── DeskBuddy_Receiver/   sketch for the NodeMCU
├── CYD_Controller/       sketch for the CYD
├── config/User_Setup.h   TFT_eSPI settings for the CYD
├── tools/
│   ├── MacAddressFinder/ prints the NodeMCU's MAC address
│   └── BacklightTest/    checks the CYD backlight
└── docs/                 images
```

## Setup

### 1. Install the software

1. Install [Arduino IDE 2](https://www.arduino.cc/en/software).
2. In Preferences, add this boards manager URL:
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
3. In Boards Manager, install **esp32 by Espressif Systems**, version **3.3.x** (the sketches will not compile on 4.x).
4. In Library Manager, install:
   - Adafruit SSD1306 (with its dependencies)
   - TFT_eSPI by Bodmer
   - XPT2046_Touchscreen by Paul Stoffregen

### 2. Configure the CYD screen

Copy `config/User_Setup.h` into your `Arduino/libraries/TFT_eSPI/` folder, replacing the existing file. If your CYD has **two USB ports**, first uncomment `#define CYD_TWO_USB`. If the screen stays white or scrambled, try the other setting.

### 3. Find the Desk Buddy's MAC address

Upload `tools/MacAddressFinder` to the NodeMCU and open Serial Monitor at **115200** baud. Copy the address it prints.

### 4. Upload the Desk Buddy

Open `DeskBuddy_Receiver`, select board **NodeMCU-32S** and **Flash Frequency 40MHz**, then upload.

### 5. Upload the remote

In `CYD_Controller/CYD_Controller.ino`, replace the placeholder with your MAC address:

```cpp
// For a MAC of 12:34:56:78:9A:BC
const uint8_t BUDDY_MAC[6] = {0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC};
```

Select board **ESP32 Dev Module**, **Flash Mode DIO** and **Flash Frequency 40MHz**, then upload.

## Using it

- **Faces & Settings tab:** tap a face, or toggle idle eye movement.
- **Draw Face tab:** Draw, Erase or Clear, then tap **Send**. The drawing stays until you pick a face.

## How it works

Both boards use ESP-NOW on channel 1 and share one packed packet format:

| Field | Size | Purpose |
|---|---|---|
| `magic` | 1 byte | Filters out unrelated packets |
| `type` | 1 byte | Face, idle toggle or bitmap |
| `value` | 1 byte | Face number or on/off |
| `chunkIndex` | 1 byte | Bitmap chunk, 0 to 7 |
| `imageId` | 2 bytes | Groups the chunks of one drawing |
| `data` | 128 bytes | Bitmap data |

A 128x64 drawing is 1,024 bytes, more than one 250-byte packet can hold, so it is sent as 8 chunks. The Buddy displays it only after all 8 arrive.

## Troubleshooting

| Problem | Fix |
|---|---|
| Upload stops at `Connecting...` | Hold **BOOT** until the upload starts. |
| Restart loop with `flash_ret == ESP_OK` or `Failed to set QIE bit` | Set Flash Mode to **DIO** and Flash Frequency to **40MHz**, then upload again. |
| Blank OLED | Check the wiring and solder joints. The code expects address `0x3C`. |
| Blank or white CYD | Check `User_Setup.h` and the two-USB setting. |
| "No reply" on the remote | Power the Buddy and check the MAC address. |
| Touch mirrored or upside down | Swap the `TOUCH_X` or `TOUCH_Y` MIN and MAX values. |

## Security note

Packets are not encrypted or authenticated, so another nearby ESP-NOW device that knows the format could send commands to the Buddy.

## License

[MIT](LICENSE)
