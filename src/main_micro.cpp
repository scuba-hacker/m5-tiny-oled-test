#include <Arduino.h>
#include <M5StickCPlus.h>
#include <U8g2lib.h>
#include <Wire.h>

namespace {

constexpr uint8_t kOledSda = 32;
constexpr uint8_t kOledScl = 33;
constexpr uint8_t kButtonAPin = 37;
constexpr uint8_t kOledAddress = 0x3C;
constexpr uint32_t kI2cClockHz = 100000;
constexpr uint16_t kFlashIntervalMs = 500;
constexpr uint32_t kPageDurationMs = 4000;

U8G2_SSD1306_64X32_1F_F_HW_I2C display(
    U8G2_R0, U8X8_PIN_NONE, kOledScl, kOledSda);

enum class Mode : uint8_t {
    Diagnostic,
    Normal,
};

Mode currentMode = Mode::Diagnostic;
bool oledReady = false;
bool whitePhase = true;
uint32_t lastFlashAt = 0;
uint8_t lastDisplayedPage = 0xFF;

void showStickStatus(const char *title, const char *detail, uint16_t colour)
{
    // Re-assert the backlight rail on every status screen; the AXP192 keeps its
    // state across ESP32 resets, so a previous run can leave it off.
    M5.Axp.SetLDO2(true);
    M5.Axp.ScreenBreath(100);
    M5.Lcd.fillScreen(TFT_BLACK);
    M5.Lcd.fillRect(0, 0, M5.Lcd.width(), 30, colour);
    M5.Lcd.setTextDatum(MC_DATUM);
    M5.Lcd.setTextColor(TFT_BLACK, colour);
    M5.Lcd.setTextSize(2);
    M5.Lcd.drawString("MICRO OLED", M5.Lcd.width() / 2, 15);

    M5.Lcd.setTextColor(TFT_WHITE, TFT_BLACK);
    M5.Lcd.drawString(title, M5.Lcd.width() / 2, 82);
    M5.Lcd.setTextColor(colour, TFT_BLACK);
    M5.Lcd.drawString(detail, M5.Lcd.width() / 2, 118);
}

bool sendOledCommand(uint8_t command)
{
    Wire.beginTransmission(kOledAddress);
    Wire.write(0x00);
    Wire.write(command);
    return Wire.endTransmission() == 0;
}

// Re-sends the charge-pump setup on every white phase. If the module was still
// powering up when the first command arrived, a one-shot setup would be lost
// and later 0xAF/0xA5 commands would light nothing.
void sendOledWhite()
{
    sendOledCommand(0xAE);
    sendOledCommand(0x8D);
    sendOledCommand(0x14);
    sendOledCommand(0xAF);
    sendOledCommand(0xA5);
}

void startDiagnosticMode()
{
    currentMode = Mode::Diagnostic;
    oledReady = false;
    whitePhase = true;
    lastFlashAt = millis();

    showStickStatus("DIAGNOSTIC", "500ms FLASH", TFT_MAGENTA);
    Serial.println("Mode: diagnostic white/black flash");

    sendOledWhite();
}

void drawStaticTest()
{
    display.clearBuffer();
    display.drawFrame(0, 0, 64, 32);
    display.setFont(u8g2_font_5x7_tr);
    display.drawStr(3, 8, "64x32 OLED");
    display.drawStr(3, 16, "SSD1306 TEST");

    for (uint8_t x = 3; x < 61; x += 4) {
        display.drawPixel(x, 20);
    }
    display.drawBox(3, 24, 13, 5);
    display.drawFrame(20, 23, 14, 7);
    display.drawCircle(45, 26, 4);
    display.drawDisc(56, 26, 3);
    display.sendBuffer();
}

void showPageOnStick(uint8_t page)
{
    const char *pageName = page == 0 ? "DIAGNOSTIC" : "BOLD STATUS";
    const uint16_t accent = page == 0 ? TFT_CYAN : TFT_GREEN;

    M5.Lcd.fillScreen(TFT_BLACK);
    M5.Lcd.fillRect(0, 0, M5.Lcd.width(), 28, accent);
    M5.Lcd.setTextColor(TFT_BLACK, accent);
    M5.Lcd.setTextDatum(MC_DATUM);
    M5.Lcd.setTextSize(2);
    M5.Lcd.drawString("MICRO OLED", M5.Lcd.width() / 2, 14);

    M5.Lcd.setTextColor(TFT_WHITE, TFT_BLACK);
    M5.Lcd.drawString("NOW SHOWING", M5.Lcd.width() / 2, 65);
    M5.Lcd.setTextColor(accent, TFT_BLACK);
    M5.Lcd.drawString(pageName, M5.Lcd.width() / 2, 108);

    M5.Lcd.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    M5.Lcd.setTextSize(1);
    M5.Lcd.drawString(page == 0 ? "Text and I2C address" : "Check and signal bars",
                      M5.Lcd.width() / 2, 148);
}

bool startNormalMode()
{
    currentMode = Mode::Normal;
    lastDisplayedPage = 0xFF;

    sendOledCommand(0xA4);
    display.setI2CAddress(kOledAddress << 1);
    oledReady = display.begin();

    if (!oledReady) {
        Serial.println("U8g2 display initialisation failed");
        showStickStatus("OLED ERROR", "INIT FAILED", TFT_RED);
        return false;
    }

    display.setContrast(255);
    showStickStatus("NORMAL MODE", "I2C 0x3C", TFT_CYAN);
    drawStaticTest();
    Serial.println("Mode: normal U8g2 pages");
    return true;
}

void updateDiagnosticMode(uint32_t now)
{
    if (now - lastFlashAt < kFlashIntervalMs) {
        return;
    }

    lastFlashAt = now;
    whitePhase = !whitePhase;
    if (whitePhase) {
        sendOledWhite();
    } else {
        sendOledCommand(0xAE);
    }
}

void drawDiagnosticPage(uint32_t now)
{
    display.clearBuffer();
    display.drawFrame(0, 0, 64, 32);
    display.setFont(u8g2_font_5x7_tr);
    display.drawStr(3, 8, "DISPLAY OK");
    display.drawStr(3, 16, "I2C 0x3C");

    const uint8_t x = 3 + ((now / 35) % 58);
    display.drawHLine(3, 27, 58);
    display.drawDisc(x, 25, 2);
    display.sendBuffer();
}

void drawBoldIndicator(uint32_t now)
{
    display.clearBuffer();
    display.drawRBox(1, 1, 37, 30, 5);

    display.setDrawColor(0);
    display.drawLine(8, 16, 15, 23);
    display.drawLine(8, 17, 15, 24);
    display.drawLine(9, 16, 15, 22);
    display.drawLine(15, 23, 31, 8);
    display.drawLine(15, 24, 31, 9);
    display.drawLine(16, 23, 32, 8);
    display.setDrawColor(1);

    const uint8_t activeBars = 1 + ((now / 330) % 3);
    const uint8_t barHeights[] = {7, 14, 21};
    for (uint8_t i = 0; i < 3; ++i) {
        const uint8_t x = 42 + i * 7;
        const uint8_t height = barHeights[i];
        if (i < activeBars) {
            display.drawBox(x, 29 - height, 5, height);
        } else {
            display.drawFrame(x, 29 - height, 5, height);
        }
    }
    display.sendBuffer();
}

void updateNormalMode(uint32_t now)
{
    if (!oledReady) {
        return;
    }

    const uint8_t page = (now / kPageDurationMs) % 2;
    if (page != lastDisplayedPage) {
        showPageOnStick(page);
        lastDisplayedPage = page;
    }

    if (page == 0) {
        drawDiagnosticPage(now);
    } else {
        drawBoldIndicator(now);
    }
}

void handleModeButton()
{
    static bool initialized = false;
    static uint8_t previousState = HIGH;
    const uint8_t currentState = digitalRead(kButtonAPin);

    if (!initialized) {
        previousState = currentState;
        initialized = true;
        return;
    }

    if (previousState == HIGH && currentState == LOW) {
        const bool selectNormal = currentMode == Mode::Diagnostic;
        showStickStatus("SWITCHING TO",
                        selectNormal ? "NORMAL MODE" : "DIAGNOSTIC",
                        selectNormal ? TFT_CYAN : TFT_ORANGE);

        while (digitalRead(kButtonAPin) == LOW) {
            delay(10);
        }
        delay(50);

        if (selectNormal) {
            startNormalMode();
        } else {
            startDiagnosticMode();
        }
    }

    previousState = currentState;
}

} // namespace

void setup()
{
    Serial.begin(115200);
    M5.begin();
    M5.Axp.SetLDO2(true);
    delay(50);
    M5.Lcd.setRotation(0);
    M5.Axp.ScreenBreath(100);
    pinMode(kButtonAPin, INPUT_PULLUP);

    Wire.begin(kOledSda, kOledScl, kI2cClockHz);
    delay(100);

    Serial.println("\nM5StickC Plus micro OLED test");
    Serial.printf("I2C: address=0x%02X SDA=%u SCL=%u clock=%lu Hz\n",
                  kOledAddress, kOledSda, kOledScl,
                  static_cast<unsigned long>(kI2cClockHz));

    // Boot into the visible hardware diagnostic. Button A switches live to
    // the normal U8g2 pages and back again without resetting the ESP32.
    startDiagnosticMode();
}

void loop()
{
    handleModeButton();

    const uint32_t now = millis();
    if (currentMode == Mode::Diagnostic) {
        updateDiagnosticMode(now);
        delay(5);
    } else {
        updateNormalMode(now);
        delay(35);
    }
}
