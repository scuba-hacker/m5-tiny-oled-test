#include <Arduino.h>
#include <M5StickCPlus.h>
#include <U8g2lib.h>
#include <Wire.h>

// Four OLEDs on one I2C bus (all at 0x3C): two 0.49" 64x32 and two 0.91"
// 128x32, all SSD1306, wired to the M5StickC Plus Grove port (SDA 32, SCL 33).
//
// All panels receive every command, so they mirror each other. The two panel
// types need different setup (COM pin config, offsets), so only one type can
// look correct at a time:
//   Button B: switch profile  MICRO (64x32 driver) <-> NARROW (128x32 driver)
//   Button A: switch mode     NORMAL content <-> raw DIAGNOSTIC white flash

namespace {

constexpr uint8_t kOledSda = 32;
constexpr uint8_t kOledScl = 33;
constexpr uint8_t kButtonAPin = 37;
constexpr uint8_t kButtonBPin = 39;
constexpr uint8_t kOledAddress = 0x3C;
constexpr uint32_t kI2cClockHz = 100000;
constexpr uint16_t kFlashIntervalMs = 500;
constexpr uint32_t kPageDurationMs = 4000;

U8G2_SSD1306_64X32_1F_F_HW_I2C microDisplay(
    U8G2_R0, U8X8_PIN_NONE, kOledScl, kOledSda);
U8G2_SSD1306_128X32_UNIVISION_F_HW_I2C narrowDisplay(
    U8G2_R0, U8X8_PIN_NONE, kOledScl, kOledSda);

enum class Profile : uint8_t { Micro, Narrow };
enum class Mode : uint8_t { Normal, Diagnostic };

Profile profile = Profile::Micro;
Mode mode = Mode::Normal;
bool whitePhase = true;
uint32_t lastFlashAt = 0;
uint8_t lastPage = 0xFF;

U8G2 &activeDisplay()
{
    return profile == Profile::Micro ? static_cast<U8G2 &>(microDisplay)
                                     : static_cast<U8G2 &>(narrowDisplay);
}

uint8_t activeWidth() { return profile == Profile::Micro ? 64 : 128; }
const char *profileName() { return profile == Profile::Micro ? "MICRO" : "NARROW"; }

void showStickStatus(const char *title, const char *detail, uint16_t colour)
{
    M5.Axp.SetLDO2(true);
    M5.Axp.ScreenBreath(100);
    M5.Lcd.fillScreen(TFT_BLACK);
    M5.Lcd.fillRect(0, 0, M5.Lcd.width(), 30, colour);
    M5.Lcd.setTextDatum(MC_DATUM);
    M5.Lcd.setTextColor(TFT_BLACK, colour);
    M5.Lcd.setTextSize(2);
    M5.Lcd.drawString("ALL OLEDS", M5.Lcd.width() / 2, 15);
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

// Zeroes the full 128x32 RAM. The micro driver only clears its own 64 columns
// (offset 32), which would leave stale pixels at the edges of the wide panels.
void clearAllRam()
{
    sendOledCommand(0x20);  // horizontal addressing
    sendOledCommand(0x00);
    sendOledCommand(0x21);  // columns 0-127
    sendOledCommand(0x00);
    sendOledCommand(0x7F);
    sendOledCommand(0x22);  // pages 0-3
    sendOledCommand(0x00);
    sendOledCommand(0x03);

    for (uint16_t sent = 0; sent < 128 * 4; sent += 16) {
        Wire.beginTransmission(kOledAddress);
        Wire.write(0x40);
        for (uint8_t i = 0; i < 16; ++i) {
            Wire.write(static_cast<uint8_t>(0));
        }
        Wire.endTransmission();
    }
}

void sendOledWhite()
{
    // Charge pump is re-sent every time in case the module missed it earlier.
    sendOledCommand(0xAE);
    sendOledCommand(0x8D);
    sendOledCommand(0x14);
    sendOledCommand(0xAF);
    sendOledCommand(0xA5);
}

void drawContent(uint32_t now)
{
    U8G2 &d = activeDisplay();
    const uint8_t w = activeWidth();
    const uint8_t page = (now / kPageDurationMs) % 2;

    d.clearBuffer();
    d.drawFrame(0, 0, w, 32);
    d.setFont(u8g2_font_5x7_tr);

    if (page == 0) {
        d.drawStr(3, 9, profile == Profile::Micro ? "MICRO 64x32" : "NARROW 128x32");
        d.drawStr(3, 18, "I2C 0x3C");
        const uint8_t span = w - 6;
        const uint8_t x = 3 + ((now / 35) % span);
        d.drawHLine(3, 27, span);
        d.drawDisc(x, 25, 2);
    } else {
        d.drawRBox(3, 3, w / 3, 26, 4);
        d.setDrawColor(0);
        d.drawLine(8, 16, 12, 22);
        d.drawLine(12, 22, 22, 9);
        d.setDrawColor(1);
        const uint8_t bars = 1 + ((now / 330) % 3);
        for (uint8_t i = 0; i < 3; ++i) {
            const uint8_t height = 7 + i * 7;
            const uint8_t x = w / 3 + 10 + i * 8;
            if (i < bars) {
                d.drawBox(x, 29 - height, 5, height);
            } else {
                d.drawFrame(x, 29 - height, 5, height);
            }
        }
    }
    d.sendBuffer();
}

// Re-initialises every panel on the bus with the selected profile's setup.
bool startProfile(Profile p)
{
    profile = p;
    mode = Mode::Normal;
    lastPage = 0xFF;

    U8G2 &d = activeDisplay();
    d.setI2CAddress(kOledAddress << 1);
    if (!d.begin()) {
        Serial.println("U8g2 begin() failed");
        showStickStatus("INIT FAILED", profileName(), TFT_RED);
        return false;
    }
    clearAllRam();
    d.setContrast(255);

    showStickStatus("NORMAL", profileName(),
                    p == Profile::Micro ? TFT_CYAN : TFT_GREEN);
    Serial.printf("Profile: %s, mode: normal\n", profileName());
    return true;
}

void startDiagnostic()
{
    mode = Mode::Diagnostic;
    whitePhase = true;
    lastFlashAt = millis();
    showStickStatus("DIAGNOSTIC", "500ms FLASH", TFT_MAGENTA);
    Serial.println("Mode: diagnostic white/black flash");
    sendOledWhite();
}

void updateDiagnostic(uint32_t now)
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

bool buttonPressed(uint8_t pin, uint8_t &previous)
{
    const uint8_t state = digitalRead(pin);
    const bool pressed = previous == HIGH && state == LOW;
    previous = state;
    return pressed;
}

void waitForRelease(uint8_t pin)
{
    while (digitalRead(pin) == LOW) {
        delay(10);
    }
    delay(50);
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
    pinMode(kButtonBPin, INPUT_PULLUP);

    Wire.begin(kOledSda, kOledScl, kI2cClockHz);
    delay(300);  // give the modules time to power up

    Serial.println("\nAll OLEDs test (A: normal/diagnostic, B: micro/narrow)");
    startProfile(Profile::Micro);
}

void loop()
{
    static uint8_t prevA = HIGH;
    static uint8_t prevB = HIGH;

    if (buttonPressed(kButtonBPin, prevB)) {
        waitForRelease(kButtonBPin);
        startProfile(profile == Profile::Micro ? Profile::Narrow : Profile::Micro);
        prevB = HIGH;
    } else if (buttonPressed(kButtonAPin, prevA)) {
        waitForRelease(kButtonAPin);
        if (mode == Mode::Normal) {
            startDiagnostic();
        } else {
            startProfile(profile);
        }
        prevA = HIGH;
    }

    const uint32_t now = millis();
    if (mode == Mode::Diagnostic) {
        updateDiagnostic(now);
        delay(5);
    } else {
        const uint8_t page = (now / kPageDurationMs) % 2;
        if (page != lastPage) {
            lastPage = page;
            Serial.printf("Page %u\n", page);
        }
        drawContent(now);
        delay(35);
    }
}
