#include <Arduino.h>
#include <M5StickCPlus.h>
#include <U8g2lib.h>
#include <Wire.h>

// Bring-up test for a 0.91-inch 128x32 SSD1306 I2C OLED on the M5StickC Plus
// Grove port (SDA 32, SCL 33).

namespace {

constexpr uint8_t kOledSda = 32;
constexpr uint8_t kOledScl = 33;
constexpr uint8_t kButtonAPin = 37;
constexpr uint8_t kDefaultAddress = 0x3C;
constexpr uint32_t kI2cClockHz = 100000;
constexpr uint32_t kPageDurationMs = 4000;
constexpr bool kVerboseScan = false;  // true: log every address, not just hits

U8G2_SSD1306_128X32_UNIVISION_F_HW_I2C display(
    U8G2_R0, U8X8_PIN_NONE, kOledScl, kOledSda);

uint8_t oledAddress = kDefaultAddress;
bool oledReady = false;
uint8_t lastPage = 0xFF;

void showStickStatus(const char *title, const char *detail, uint16_t colour)
{
    M5.Axp.SetLDO2(true);
    M5.Axp.ScreenBreath(100);
    M5.Lcd.fillScreen(TFT_BLACK);
    M5.Lcd.fillRect(0, 0, M5.Lcd.width(), 30, colour);
    M5.Lcd.setTextDatum(MC_DATUM);
    M5.Lcd.setTextColor(TFT_BLACK, colour);
    M5.Lcd.setTextSize(2);
    M5.Lcd.drawString("OLED 128x32", M5.Lcd.width() / 2, 15);
    M5.Lcd.setTextColor(TFT_WHITE, TFT_BLACK);
    M5.Lcd.drawString(title, M5.Lcd.width() / 2, 82);
    M5.Lcd.setTextColor(colour, TFT_BLACK);
    M5.Lcd.drawString(detail, M5.Lcd.width() / 2, 118);
}

bool probeOled()
{
    Wire.beginTransmission(oledAddress);
    return Wire.endTransmission() == 0;
}

// Scans 0x08-0x77 and returns the first address that ACKs (0 if none).
// Error codes: 0 ACK, 2 NACK on address, 3 NACK on data, 4 other, 5 timeout.
uint8_t scanBus()
{
    Wire.setTimeOut(20);
    Serial.printf("Scanning 0x08-0x77 on SDA=%u SCL=%u\n", kOledSda, kOledScl);

    uint8_t first = 0;
    for (uint8_t addr = 0x08; addr <= 0x77; ++addr) {
        Wire.beginTransmission(addr);
        const uint8_t err = Wire.endTransmission();

        if (err == 0 || kVerboseScan) {
            Serial.printf("  0x%02X: %s (err %u)\n", addr,
                          err == 0 ? "ACK" : "-", err);
        }
        if (err != 0 && err != 2) {
            Serial.printf("  0x%02X: unexpected bus error %u\n", addr, err);
        }
        if (err == 0 && first == 0) {
            first = addr;
        }
    }
    Serial.printf("Scan done: %s\n", first ? "device found" : "nothing found");
    return first;
}

void drawTextPage()
{
    display.clearBuffer();
    display.drawFrame(0, 0, 128, 32);
    display.setFont(u8g2_font_6x10_tr);
    display.drawStr(4, 12, "128x32 SSD1306 OK");
    char line[24];
    snprintf(line, sizeof(line), "I2C 0x%02X SDA32 SCL33", oledAddress);
    display.drawStr(4, 24, line);
    display.sendBuffer();
}

void drawGraphicsPage(uint32_t now)
{
    display.clearBuffer();
    display.drawFrame(0, 0, 128, 32);
    display.drawBox(4, 4, 20, 24);
    display.drawCircle(40, 16, 10);
    display.drawDisc(66, 16, 8);
    display.drawTriangle(80, 26, 90, 6, 100, 26);

    const uint8_t x = 4 + ((now / 30) % 118);
    display.drawHLine(4, 29, 120);
    display.drawBox(x, 27, 6, 4);
    display.sendBuffer();
}

} // namespace

void setup()
{
    Serial.begin(115200);

    M5.begin();
    M5.Axp.SetLDO2(true);
    delay(50);
    M5.Lcd.setRotation(0);
    pinMode(kButtonAPin, INPUT_PULLUP);

    showStickStatus("CONNECTING", "I2C 0x3C", TFT_YELLOW);
    Wire.begin(kOledSda, kOledScl, kI2cClockHz);
    delay(300);  // give the module time to power up

    Serial.println("\n0.91in 128x32 OLED test");

    const uint8_t found = scanBus();
    if (found == 0) {
        showStickStatus("NOT FOUND", "A: RESCAN", TFT_RED);
        return;
    }

    oledAddress = found;
    char detail[16];
    snprintf(detail, sizeof(detail), "FOUND 0x%02X", found);
    showStickStatus("SCAN OK", detail, TFT_GREEN);
    delay(1000);

    display.setI2CAddress(oledAddress << 1);
    oledReady = display.begin();
    if (!oledReady) {
        showStickStatus("INIT FAILED", "A: RESCAN", TFT_RED);
        return;
    }
    display.setContrast(255);
    showStickStatus("OLED OK", detail, TFT_GREEN);
}

void loop()
{
    // Not ready (not found or init failed): Button A restarts to rescan.
    if (!oledReady) {
        if (digitalRead(kButtonAPin) == LOW) {
            ESP.restart();
        }
        delay(50);
        return;
    }

    const uint32_t now = millis();
    const uint8_t page = (now / kPageDurationMs) % 2;
    if (page != lastPage) {
        lastPage = page;
        Serial.printf("Page %u\n", page);
    }
    if (page == 0) {
        drawTextPage();
    } else {
        drawGraphicsPage(now);
    }
    delay(30);
}
