# Micro OLED diagnostics

## Hardware and target

- Host: M5StickC Plus
- Display: 0.49-inch monochrome OLED, 64 x 32 pixels
- Connection: M5StickC Plus Grove/HY2.0 port
- Grove power: 5 V
- OLED stated supply range: 3.3 V to 5 V
- SDA: GPIO 32 (yellow Grove wire)
- SCL: GPIO 33 (white Grove wire)
- I2C clock used: 100 kHz
- Confirmed I2C address: `0x3C` (7-bit form)
- Test source: `src/main_micro.cpp`
- PlatformIO environment: `micro_oled`

Build and upload with:

```sh
pio run -e micro_oled -t upload
```

The serial adapter has appeared as:

```text
/dev/cu.usbserial-5552BE2616
/dev/tty.usbserial-5552BE2616
```

The `tty` path was more reliable during later uploads:

```sh
pio run -e micro_oled -t upload \
  --upload-port /dev/tty.usbserial-5552BE2616
```

## Final status

All four OLEDs have been shown to work and to be driven at the same time:
two 0.49" 64 x 32 modules and two 0.91" 128 x 32 modules, in parallel on the
Grove bus, all at `0x3C`. The sections from "Displays tested" through
"Recommended next checks" below are the history of the investigation into the
second 0.49" module and are kept for reference.

- **Root cause of the second 0.49" module's behaviour:** a bad solder joint,
  from manufacture, on the module's pre-installed header. This explains the
  intermittent ACKs, the unrepeatable raw flash results, and why no software
  sequencing change gave consistent behaviour. A broken jumper wire (SDA to the
  breadboard) later caused a similar silent bus on a 0.91" board. When a module
  is intermittent, check solder joints and continuity before changing firmware.
- The "charge pump lost at power-up" hypothesis below was implemented
  (`sendOledWhite()` resends the full sequence) but turned out not to be the
  cause. The solder joint was. The resend is harmless and was kept.
- The Stick's own LCD going blank was a separate problem: the AXP192 keeps its
  state across ESP32 resets, so the backlight rail can stay off. Every status
  screen now re-asserts `SetLDO2(true)` and `ScreenBreath(100)`. A 6 second
  power-button hold resets the power chip.
- Limitation: on a shared bus and address, only one panel type can display
  correctly at a time (see "Four displays on one bus"). A TCA9548A I2C
  multiplexer would be needed for all four to be correct simultaneously.

### PlatformIO environments

| Environment | Source | Purpose |
| --- | --- | --- |
| `micro_oled` | `src/main_micro.cpp` | 0.49" 64 x 32 bring-up and raw diagnostics |
| `oled91` | `src/main_oled91.cpp` | 0.91" 128 x 32 bring-up with I2C scan |
| `all_oleds` | `src/main_all_oleds.cpp` | all four displays; B = profile, A = mode |
| `release` | everything except the three above | the main application |

## Build isolation

`platformio.ini` contains a separate `micro_oled` environment. Its
`build_src_filter` compiles only `src/main_micro.cpp`.

The normal `release` environment explicitly excludes `main_micro.cpp`. This is
required because both `main.cpp` and `main_micro.cpp` define Arduino `setup()`
and `loop()` functions. Without the filters, linking fails with multiple
definitions of both functions.

## Displays tested

Two nominally identical OLED modules from the same pair were tested.

The first module worked with the initial micro OLED application. It displayed:

```text
DISPLAY OK
I2C 0x3C
```

It also displayed the graphical page containing a large check mark and signal
bars.

The second module is the subject of the remaining diagnostics. Its behavior has
been inconsistent:

- It has repeatedly acknowledged at address `0x3C`.
- At other boots, a probe at `0x3C` did not receive an ACK.
- On one test it illuminated all pixels white briefly in response to the raw
  all-pixels-on command.
- Repeating what was believed to be the same raw test later produced no light.
- It has not displayed framebuffer graphics under any tested driver or memory
  addressing scheme.
- One runtime build successfully flashed the complete panel white and black at
  500 ms intervals using raw display-control commands. Later attempts to retain
  that behavior after removing the address scan did not illuminate the OLED.

## M5StickC Plus status screen

The built-in Stick LCD was enabled and used to show diagnostic state. LDO2 must
be explicitly enabled because an earlier test disabled the LCD backlight rail:

```cpp
M5.Axp.SetLDO2(true);
```

Status screens used during testing included:

- Yellow: connecting
- Orange: waiting/retrying
- Green: OLED connected
- Red: not found, initialization failure, or unstable I2C commands
- Cyan: SSD1306 RAM test
- Purple: SH1106 RAM test
- Magenta: raw all-pixels test

An address ACK only indicates that an I2C slave acknowledged its address. It
does not prove that display initialization or framebuffer writes succeeded.

## I2C scanning

Several scanning strategies were tested:

1. Full scan of addresses `0x01` through `0x7E`.
2. Probes of only standard SSD1306 addresses `0x3C` and `0x3D`.
3. A bounded 20-address scan from `0x30` through `0x43`.
4. Repeated probes of the confirmed address `0x3C`.

The full scan could remain on the yellow connecting screen for a long time when
the bus or module was not responding. `Wire.endTransmission()` did not always
honor the requested timeout closely enough for 126 consecutive probes.

The bounded scan detected the replacement module at `0x3C`. The module did not
appear at another address.

## Graphics drivers tested

The following U8g2 64 x 32 drivers were compiled, uploaded, and tested at
address `0x3C`:

```cpp
U8G2_SSD1306_64X32_1F_F_HW_I2C
U8G2_SSD1306_64X32_NONAME_F_HW_I2C
U8G2_SH1106_64X32_F_HW_I2C
```

None produced visible graphics on the second module.

The first module originally worked with:

```cpp
U8G2_SSD1306_64X32_1F_F_HW_I2C
```

## Raw all-pixels test

The test bypassed framebuffer addressing and sent individual controller
commands using I2C control byte `0x00`:

```text
0xAE  display off
0x8D  SSD1306 charge-pump command
0x14  enable internal charge pump
0xAF  display on
0xA5  illuminate all pixels, ignoring display RAM
```

On one run, the replacement OLED flashed completely white for approximately
three seconds. This demonstrated at that moment that:

- The module was powered.
- The controller accepted commands at `0x3C`.
- The OLED glass could illuminate.
- The internal charge pump could operate.

The test then sent `0xA4` to resume displaying RAM. The screen went black, as
expected if RAM was blank or incorrectly addressed.

Later attempts at the all-white test did not illuminate the panel, including an
attempt reconstructed with the same 20-address scan, 10 ms Wire timeout, single
command writes, three-second hold, and final `0xA4`.

After removing blocking delays, one firmware build successfully alternated:

```text
0xAF, 0xA5   display on, all pixels on
0xAE         display off
```

Each state lasted 500 ms and produced a visible 50% duty-cycle white/black flash
on the second OLED. The test was non-blocking, so the mode button remained
responsive while it ran.

That successful build still performed the bounded 20-address scan from `0x30`
through `0x43` before issuing the raw commands. Its serial output contained a
mixture of Wire error 2 and error 5 responses, with an ACK at `0x3C`.

The scan was then removed because `0x3C` was already confirmed and because
probing unrelated addresses produced many timeouts. After removal, the same raw
white/black command loop no longer illuminated the OLED.

A follow-up build attempted to preserve only the potentially useful parts of
the scan sequence:

- Wait 100 ms after `Wire.begin()`.
- Perform one address-only transaction at `0x3C`.
- Continue with the raw white/black command loop regardless of that probe's
  result.

That build also produced no visible OLED output. Therefore the successful
flashing cannot currently be attributed simply to a settling delay or one
`0x3C` wake-up transaction.

## Direct framebuffer tests

U8g2 was also used only as an in-memory drawing engine while controller setup
and framebuffer transfer were handled manually.

An SSD1306 horizontal-addressing transfer was attempted with:

```text
0x20, 0x00       horizontal addressing mode
0x21, 32, 95     visible 64-column range with a 32-column offset
0x22, 0, 3       four pages for 32 rows
```

The 256-byte U8g2 buffer was then written with I2C data control byte `0x40`.
No graphics appeared.

A 128-column SSD1306 RAM test was attempted across columns `0` through `127`
and pages `0` through `3`, writing `0xAA` stripe data. Execution appeared to
stall during this transfer and never advanced to the following Stick status
screen.

An SH1106 page-addressing test was then moved ahead of the SSD test. It used
pages `0` through `3`, column commands, and 132 data bytes per page. The Stick
showed the purple SH1106 test screen, but the OLED displayed nothing.

## Bus recovery and retries

Experiments also included:

- Increasing the Wire timeout from 10 ms to 100 ms.
- Retrying the `0x3C` probe up to 20 times.
- Retrying each controller command three times.
- Ending and restarting the ESP32 Wire peripheral.
- Pulsing SCL nine times and issuing a manual STOP condition to recover a slave
  left part-way through a transaction.
- Automatically retrying after a failed startup.

These changes did not produce repeatable framebuffer output. Some also changed
the timing and bus state enough that they could not be considered exact
repetitions of the earlier white test. The later runtime flasher worked in one
specific build but stopped working when the preliminary address scan was
removed.

## Runtime mode selection

Both the original application and raw diagnostic are present in the same
`micro_oled` binary. No conditional compilation is used.

Earlier builds showed a three-second `SELECT MODE / HOLD A: DIAG` window at
boot. Button A was later changed to switch modes later while the program is running.
Switching is performed directly without restarting the ESP32:

- Normal mode to diagnostic mode: starts the intended 500 ms white/black raw
  flasher.
- Diagnostic mode to normal mode: leaves raw mode and initializes the original
  U8g2 display application.

Earlier restart-based switching required two presses because the requested mode
did not survive the M5 reset path reliably. That mechanism was removed. The
button is read directly on GPIO 37. A later blocking delay also prevented button
handling while the Stick displayed `SHOULD BE WHITE`; that delay was removed and
the diagnostic loop was made non-blocking.

The boot-time three-second selection window has since been removed. The
firmware now boots straight into diagnostic mode; Button A switches live to the
normal application and back.

## Current conclusion

The first OLED and the M5StickC Plus software/hardware path have been proven to
work at GPIO 32/33 and address `0x3C`.

The current evidence is inconsistent but establishes several useful facts:

1. The second module is detected at `0x3C`.
2. Raw display-on/all-pixels-on and display-off commands have produced both a
   brief white flash and, in one build, a working 500 ms white/black flasher.
3. The OLED glass, controller command path, power, and charge pump have therefore
   all worked at least intermittently.
4. No SSD1306 or SH1106 framebuffer method has produced visible graphics on the
   second module.
5. The same host, pins, address, and original driver worked with the first
   module.

Framebuffer initialization/addressing remains unresolved, but the loss of the
RAM-independent flasher after a software sequencing change also indicates a
lower-level intermittent or state-dependent issue. Possible causes include:

- A controller variant not correctly identified by its listing.
- A non-standard display-RAM layout or required initialization sequence.
- A module fault affecting RAM data while still accepting control commands.
  (This was close: the fault was a bad header solder joint.)
- Remaining intermittent electrical behavior, because ACK failures were seen
  during earlier tests.

The evidence does not support an alternate I2C address as the cause. Address
`0x3C` is established. The one working flasher was RAM-independent and did not
prove that framebuffer data could be stored and displayed.

## Latest result

The most recent firmware removed the address scan, defaulted immediately to
diagnostic mode, waited 100 ms after starting Wire, and sent one address-only
probe to `0x3C` before the raw flasher commands. The M5Stick application ran,
but the external OLED showed nothing.

This means the previously working flashing behavior has not yet been reproduced
without the 20-address scan. The exact side effect of that scan—timing, repeated
START/STOP cycles, timeout-driven peripheral recovery, or controller state—is
not yet known.

## Current firmware layout (after code cleanup)

`src/main_micro.cpp` was cleaned up to remove the experimental scan, retry,
bus-recovery and RAM-test code. It now contains only:

- `startDiagnosticMode()`: shows the magenta Stick screen and sends the raw
  white command sequence (`sendOledWhite()`).
- `updateDiagnosticMode()`: non-blocking 500 ms white/black toggle.
- `startNormalMode()`: sends `0xA4`, then initializes
  `U8G2_SSD1306_64X32_1F_F_HW_I2C` at `0x3C` and runs the two U8g2 pages
  (text/I2C address, check mark and signal bars), 4 s each.
- `handleModeButton()`: Button A (GPIO 37) switches modes without a reset.

Both `micro_oled` and `release` environments build cleanly (`micro_oled` verified
after the cleanup).

## Disproved hypothesis: charge pump lost at power-up (real cause: solder joint)

The one-shot setup (`0xAE, 0x8D, 0x14, 0xAF, 0xA5`) was previously sent only
once at the start of diagnostic mode, immediately after boot. The later toggle
only resent `0xAF, 0xA5` and `0xAE`; the charge pump enable was never repeated.

The 20-address scan that coincided with the working flasher took a long time
because of timeouts, so it delayed the first OLED command by a significant
amount. That fits a simple explanation: the module (powered from the Grove rail
at boot) was not ready for the first commands, silently losing the charge-pump
enable, and without the pump `0xAF` produces no light. The earlier 100 ms delay
plus single probe would be too short to cover that.

Firmware change made to test this: `sendOledWhite()` now re-sends the complete
sequence, including `0x8D, 0x14`, on every white phase, so the module should
start flashing as soon as it becomes ready regardless of boot timing. The change is still in the firmware, but the real cause was the module's bad
header solder joint (see Final status), not charge-pump timing.

If it works, the same late-readiness might explain framebuffer failures too:
`startNormalMode()` runs `display.begin()` once, so a delay or retry before it
may be needed. If it does not work, continue with the checks below.

## Recommended next checks (historical)

0. Flash the current firmware (`pio run -e micro_oled -t upload`) and see
   whether the flasher now runs on the second module from a cold boot. Also try
   power-cycling the Stick with the OLED already attached.
1. Reconnect the original known-good OLED without changing firmware or wiring.
   If it works, the second module is isolated as the fault.
2. Measure voltage directly at the second module's VCC and GND pins while it is
   connected, rather than only at the Grove source.
3. Check continuity from the Stick connector to all four OLED pins while gently
   moving the cable or adapter.
4. Inspect and reflow the second module's header solder joints if appropriate.
5. If a logic analyzer or oscilloscope is available, compare SDA/SCL ACK and
   command traffic between the working and non-working modules.
6. Test the second OLED with a separate known-good microcontroller and a minimal
   SSD1306 example.
7. Preserve the working raw flasher as a regression test while investigating
   RAM addressing; it confirms immediately that basic power and controller
   commands still work.

Swapping only the OLED module between the working and failing cases is the most
useful next experiment because it separates software, M5StickC Plus, cable, and
module faults with minimal ambiguity.

## Additional displays: 0.91-inch 128 x 32 SSD1306

- Same Grove pins (SDA 32, SCL 33), address `0x3C`, 100 kHz.
- Test source `src/main_oled91.cpp`, PlatformIO environment `oled91`
  (driver `U8G2_SSD1306_128X32_UNIVISION_F_HW_I2C`). It scans `0x08`-`0x77`
  and reports the first ACK on the Stick screen and on serial.
- First board: the scan returned err 2 (NACK) for every address on both
  SDA/SCL orders. The cause was a broken jumper wire (SDA from the display
  board to the breadboard), found by continuity testing. After fixing it the
  display worked. Err 2 on every address means the bus is idle but nothing is
  answering: check power and continuity before suspecting firmware.
- A second identical board was tested next and also worked.

## Four displays on one bus

Two 0.49" (64 x 32) and two 0.91" (128 x 32) panels are connected in parallel
on the Grove bus. All answer at `0x3C`, so every write reaches all four and
they mirror each other. All four light up.

Test source `src/main_all_oleds.cpp`, environment `all_oleds`:

- Button B: switch profile MICRO (64 x 32 driver) / NARROW (128 x 32 driver).
  Each switch re-runs the driver's `begin()` (reconfiguring every panel) and
  clears the full 128 x 32 RAM.
- Button A: switch normal content / raw diagnostic flash.

Observed on hardware:

| Profile | 0.49" panels | 0.91" panels |
| --- | --- | --- |
| MICRO | correct | not full width or height; only the lower part of the animation is visible; stale pixels at the edges before RAM clearing was added |
| NARROW | graphics zoomed into the bottom-right quadrant | full width, correct |

This follows from the two drivers' init sequences. They differ in the COM pin
configuration (`0xDA`: `0x12` for the 64 x 32 driver, `0x02` for the 128 x 32
driver), pre-charge and VCOMH, and the 64 x 32 driver writes with a 32-column
offset. The controller keeps whichever settings were sent last, so one panel
type is always wrong when both share a bus and an address. Showing a correct
image on all four at once needs separate buses, for example a TCA9548A
I2C multiplexer.
