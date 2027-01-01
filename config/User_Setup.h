// TFT_eSPI setup for the ESP32-2432S028R "Cheap Yellow Display"
// Replace Arduino/libraries/TFT_eSPI/User_Setup.h with this file.
#define USER_SETUP_INFO "CYD_2432S028R"

// Uncomment ONLY if your board has TWO USB ports (micro-USB and USB-C)
// #define CYD_TWO_USB

#ifdef CYD_TWO_USB
  #define ST7789_DRIVER
  #define TFT_RGB_ORDER TFT_BGR
  #define TFT_INVERSION_OFF
#else
  #define ILI9341_2_DRIVER
#endif

#define TFT_WIDTH  240
#define TFT_HEIGHT 320

// Display pins (HSPI)
#define TFT_MISO 12
#define TFT_MOSI 13
#define TFT_SCLK 14
#define TFT_CS   15
#define TFT_DC    2
#define TFT_RST  -1   // tied to the ESP32 reset line
#define TFT_BL   21   // backlight
#define TFT_BACKLIGHT_ON HIGH

#define USE_HSPI_PORT // leaves the other SPI bus free for touch

#define LOAD_GLCD
#define LOAD_FONT2
#define LOAD_FONT4
#define LOAD_GFXFF
#define SMOOTH_FONT

#define SPI_FREQUENCY      55000000  // try 40000000 if you see glitches
#define SPI_READ_FREQUENCY 20000000

// No TOUCH_CS on purpose: the XPT2046 is on its own pins and is driven by
// the XPT2046_Touchscreen library. A "TOUCH_CS not defined" warning is normal.
