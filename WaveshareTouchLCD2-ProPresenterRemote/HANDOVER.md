# ProRemote — ESP32 ProPresenter Remote

## Project Handover & Development Context

> **Checked against the source on 2026-12-23.** Where the two disagree, the source wins:
>
> | Topic | This document | Firmware |
> | - | - | - |
> | Main source file | `WaveShareProRemoteMVP.cpp` | Now `ProRemote.cpp` |
> | Clear Slide GPIO | Unconfirmed | 18 (the `[PINS]` debug log still labels it 17) |
> | Sleep timeout | 10 minutes | 7 minutes |
> | Button lockout | 12 ms originally | 80 ms after a press, then released for a further 40 ms to re-arm |
> | Battery multiplier | 3.26 recommended | 3.26 already applied |
> | Battery display | One decimal place | Two decimal places |
> | Status text | Prefer ASCII | Still uses the Unicode ellipsis in busy messages |
> | Credentials | In the firmware | In `secrets.h`, which git ignores |
>
> Toolchain: ESP32 core 3.3.5, GFX Library for Arduino 1.6.3, Arduino_JSON 0.2.0. Exact board options are in `build.sh`.
>
> The original MVP at `fac399c` matched the working remote on 2026-12-23 apart from build timestamps and hashes. The UI notes below describe that baseline.
>
> Ember replaces section 8's display with a strip renderer in `Ember.h`. The UI task owns the screen model. A successful slide poll ends the connecting state even when no slide is selected. The optional `total_cues` comes from the existing poll. Tapping toggles the details panel. See the README and `extras/render_test.cpp` for the current display and host checks.

## 1. Project overview

ProRemote is a custom-built, battery-powered, handheld remote for controlling Renewed Vision ProPresenter via its HTTP API over Wi-Fi.

The hardware is housed in a custom-designed 3D-printed enclosure with six physical buttons and a colour touchscreen.

The project has progressed through extensive prototyping, troubleshooting and performance optimisation. The current firmware is a working, high-performance baseline that should be preserved.

### Primary design priorities

In order of importance:

1. Extremely responsive physical buttons.

2. Reliable delivery of commands to ProPresenter.

3. Consistent performance without random latency spikes.

4. Long battery standby life.

5. Clear and attractive user interface.

6. Additional functionality.

**Performance and reliability are significantly more important than new features or architectural elegance.**

The remote should feel instantaneous. The user should be able to rapidly press NEXT or PREVIOUS four or more times per second and see ProPresenter keep up.

---

## 2. Hardware

### Main development board

**Waveshare ESP32-S3-Touch-LCD-2**

Do not confuse this with the Waveshare 3.5-inch board. They have significantly different power-management hardware.

Official documentation:

- [https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-2](https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-2)

- [https://docs.waveshare.com/ESP32-S3-Touch-LCD-2](https://docs.waveshare.com/ESP32-S3-Touch-LCD-2)

Schematic:

- [https://files.waveshare.com/wiki/ESP32-S3-Touch-LCD-2/ESP32-S3-Touch-LCD-2-SchDoc.pdf](https://files.waveshare.com/wiki/ESP32-S3-Touch-LCD-2/ESP32-S3-Touch-LCD-2-SchDoc.pdf)

### Components

| Component | Details |
| - | - |
| MCU | ESP32-S3 |
| Display | 2-inch, 240 × 320 LCD |
| LCD controller | ST7789 |
| Touch controller | CST816D family |
| IMU | QMI8658C |
| Battery | Single-cell 3.7 V LiPo |
| Current battery | 123040, nominal 1400 mAh |
| Charging | Onboard USB-C charging circuit |
| Enclosure | Custom 3D-printed handheld remote |
| Controls | Six physical active-low buttons |

The board does not have the AXP2101 PMIC found on some other Waveshare products.

### Display and peripheral pin assignments

| Function | GPIO |
| - | -: |
| LCD SCLK | 39 |
| LCD MOSI | 38 |
| LCD MISO | 40 |
| LCD DC | 42 |
| LCD CS | 45 |
| LCD backlight | 1 |
| Touch I²C SDA | 48 |
| Touch I²C SCL | 47 |
| Battery ADC | 5 |

LCD reset is configured as `-1` in Arduino_GFX.

Display rotation is 2.

Backlight PWM is configured for 5000 Hz, 10-bit resolution, approximately 80% brightness.

---

## 3. Physical buttons and ProPresenter API

All physical buttons are active-low, using `INPUT_PULLUP`, with the switch connecting the GPIO to ground.

| Button | GPIO | HTTP GET endpoint |
| - | -: | - |
| Next Slide | 2 | `/v1/trigger/next` |
| Previous Slide | 6 | `/v1/trigger/previous` |
| Clear Slide | Verify current source | `/v1/clear/layer/slide` |
| Clear All | 21 | `/v1/clear/group/Clear%20All/trigger` |
| Focus Previous Presentation | 7 | `/v1/presentation/previous/focus` |
| Focus Next Presentation | 14 | `/v1/presentation/next/focus` |

The ProPresenter API normally uses port 50001.

Network credentials and ProPresenter host address are currently configured in the firmware. Copy these from the working source or configure them for the target environment. Do not publish credentials in a public repository.

### Important GPIO lessons

**GPIO20 must not be used for a button.**

GPIO19 and GPIO20 are the ESP32-S3 native USB data pins.

Using GPIO20 for Focus Next caused:

- Multiple phantom button presses.

- Commands being triggered when USB was connected.

- Commands being triggered during reboot.

- Loss of USB serial connectivity.

- Difficulty uploading replacement firmware.

Moving Focus Next to GPIO14 resolved this issue.

**GPIO17 is also problematic on this particular board.**

It is labelled CAM_PWDN in the schematic. When configured as a button input with an internal pull-up, it remained around 0.6 V and registered LOW continuously.

GPIO15 or GPIO16 were suggested as alternatives for Clear Slide. Inspect the latest working firmware and physical wiring to establish the final assignment.

Do not assume a GPIO is freely available just because it appears on the Waveshare header pinout. Check the schematic and ESP32-S3 peripheral assignments.

---

## 4. Development environment

The project was developed using Arduino IDE on macOS.

Previous source location:

`~/Documents/Arduino/WaveShare ProRemoteMVP/WaveShareProRemoteMVP/`

The main source has previously been named:

`WaveShareProRemoteMVP.cpp`

### Dependencies

- ESP32 Arduino core

- Arduino_GFX_Library

- Arduino_JSON

- WiFi

- HTTPClient

- FreeRTOS, supplied by ESP32 Arduino core

- ESP32 sleep and RTC GPIO APIs

- Waveshare CST816 touch driver

Project-local files include:

- `bsp_cst816.h` and its implementation

- `DejaVu72.h`

- `FreeSansBold18pt7b.h`

- `FreeSansBold12pt7b.h`

Copy the entire working project directory to the new computer, not just the main source file.

The current firmware uses the newer ESP32 Arduino LEDC API:

```cpp
ledcAttach(pin, frequency, resolution);
ledcWrite(pin, duty);
```

This is consistent with Arduino ESP32 core 3.x. The exact installed version should be recorded from the working environment.

### Critical Arduino IDE setting

**Tools → USB CDC On Boot → Enabled**

Without this setting, the firmware may run normally but the native USB Serial Monitor will be empty.

Serial debugging is configured at 115200 baud.

### Recovering from a broken USB configuration

If firmware interferes with native USB:

1. Hold the physical BOOT button.

2. Press and release RESET.

3. Release BOOT after entering download mode.

4. Select the newly enumerated serial port.

5. Upload corrected firmware.

BOOT and RESET are different buttons!

---

## 5. Firmware architecture — preserve this

The current architecture is based closely on a proven M5StickC Plus ProPresenter remote.

The M5StickC implementation was consistently extremely responsive. Earlier Waveshare implementations were not.

Replicating the M5StickC architecture, simplifying the display stack and correcting button detection eventually produced comparable performance.

### Data flow

```text
Physical buttons
       |
       v
Arduino loop()
       |
       v
Command queue (cmdQ)
       |
       v
HTTP task — Core 0
       |
       v
ProPresenter HTTP API
       |
       v
UI queue (uiQ)
       |
       v
UI task — Core 1
       |
       v
LCD display
```

### Tasks

| Task | Core | Priority | Stack allocation in last full source |
| - | -: | -: | -: |
| httpTask | 0 | 4 | 6144 bytes |
| uiTask | 1 | 2 | 4096 bytes |
| sleepTask | 1 | 1 | 3072 bytes |
| battTask | 1 | 1 | 2048 bytes |

Check the latest working source before changing stack allocations.

### Command queue

- 64 entries.

- Small command messages containing a command enum.

- Physical button handling enqueues commands without waiting for networking.

- Commands are processed sequentially in the HTTP task.

- No intentional command coalescing or deduplication.

- Each valid button press should produce one action.

### UI queue

- 32 entries.

- Carries status text, Wi-Fi state, slide index and battery voltage.

- UI rendering is handled by a dedicated task.

- Cached UI values prevent unnecessary redraws.

### Critical architectural rules

- Do not perform HTTP requests in the button-reading loop.

- Do not put display rendering in the button-reading loop.

- Do not introduce long delays into button handling.

- Do not introduce automatic retries for non-idempotent slide commands without considering duplicate execution.

- Do not replace the working networking implementation simply because another approach looks more elegant.

- Preserve the working architecture when adding features.

---

## 6. Button responsiveness

Button handling was one of the most difficult parts of the project.

Earlier implementations required a button to remain LOW for a debounce period before accepting the press. This caused many legitimate fast presses to be missed.

The successful implementation instead uses:

- Immediate HIGH-to-LOW edge detection.

- One independent state object per button.

- Re-arming when the button is released.

- A short bounce lockout.

- Non-blocking queue submission.

The original successful lockout was 12 ms.

A later debounce/re-arm patch was introduced during investigation of phantom Focus Next presses. Those presses ultimately correlated with the GPIO20 USB conflict.

Inspect the current implementation before changing debounce behaviour again.

The key requirement is that the remote must register rapid physical button presses without requiring the user to hold the button down.

### Historical performance findings

Earlier versions exhibited:

- HTTP calls taking approximately 300–600 ms.

- Occasional delays of 1–3 seconds.

- Background polls blocking button commands.

- Lost physical button presses.

- Wi-Fi connection instability.

A simplified firmware test demonstrated successful HTTP trigger requests in approximately 20–80 ms.

This proved the hardware and network were capable of excellent responsiveness.

The current M5Stick-style architecture was subsequently reported to feel as responsive as the M5StickC remote.

Do not reintroduce the earlier blocking button-handling designs.

---

## 7. Networking

The working firmware uses:

- Wi-Fi station mode.

- Wi-Fi power saving disabled while awake.

- A single HTTP task responsible for HTTP requests.

- HTTP/1.0.

- `Connection: close`.

- `setReuse(false)`.

- TCP no-delay configuration.

- HTTP timeout of approximately 2000 ms.

Wi-Fi connection attempts are rate-limited to avoid repeatedly calling `WiFi.begin()` while a connection is already in progress.

Earlier versions repeatedly generated:

```text
wifi:sta is connecting, cannot set config
```

Avoid regressing to that behaviour.

### Trigger requests

A button action sends one HTTP GET request to its assigned endpoint.

The existing implementation expects HTTP 204 No Content for successful trigger requests.

The UI receives an appropriate status message, such as:

```text
NEXT OK
PREV OK
CLEAR ALL OK
FOCUS NEXT OK
```

### Slide status polling

The active slide index is retrieved from:

`/v1/presentation/slide_index`

The response is parsed using Arduino_JSON.

The API returns a zero-based index, which is converted to a one-based slide number for display.

The last full working source uses:

- Background polling interval: 250 ms.

- Post-trigger polling delay: 150 ms.

- Command queue drained before background polling.

Earlier versions used 500 ms polling.

Optimistic local slide increment/decrement was deliberately commented out in the later source. The displayed slide number should reflect the actual polled ProPresenter state.

### Potential future alternative

ProPresenter supports a persistent status subscription endpoint:

`POST /v1/status/updates`

The request body contains an array of subscribed status endpoints.

The response is a persistent chunked HTTP stream containing JSON updates separated by CR-LF-CR-LF.

Important: HTTP chunk boundaries do not necessarily align with complete JSON messages.

The developer has previously implemented this protocol successfully in JavaScript.

A future ESP32 implementation could potentially eliminate frequent polling, but this is an experimental enhancement, not a required redesign of the working firmware.

---

## 8. User interface

The firmware originally used LVGL.

LVGL was removed during performance troubleshooting in favour of direct Arduino_GFX rendering.

The current UI uses:

- Deep navy background.

- Blue accent strip.

- Header reading PRO REMOTE.

- Wi-Fi connection indicator.

- Battery voltage with colour-coded thresholds.

- Large centred slide number.

- Status footer.

- Smooth custom fonts.

- Redraw-on-change behaviour.

The UI task owns display drawing.

Do not continuously clear and redraw the entire screen. Earlier versions produced noticeable flickering.

Current fonts:

- DejaVu72 for large slide numbers.

- FreeSansBold18pt7b for the title.

- FreeSansBold12pt7b for smaller labels and status text.

The user is happy with the current visual design.

---

## 9. Power management — critical discovery

### Normal operation

Earlier measurements showed approximately 180–185 mA during normal operation, although consumption varies with screen brightness and activity.

Turning off the backlight alone was insufficient to achieve useful standby life.

### Deep sleep

The remote enters deep sleep after 10 minutes without user interaction.

Physical button presses and detected touchscreen activity reset the inactivity timer.

The original sleep implementation:

1. Displayed a Sleeping status.

2. Turned off the LCD backlight.

3. Configured GPIO2 as an RTC wake input.

4. Called `esp_deep_sleep_start()`.

However, this produced a measured standby current of **7.4 mA**.

### Major breakthrough

ESP32 deep sleep does not automatically put external peripheral controllers into their own low-power modes.

Explicitly sleeping the LCD controller and other peripherals reduced measured standby current to:

**0.8 mA**

This is an approximately 89% reduction in standby current.

The remote was successfully woken afterwards and resumed controlling ProPresenter.

This is a confirmed working hardware result, not merely a theoretical estimate.

### LCD sleep helper

```cpp
static void sleepLCD() {
  Serial.println("[SLEEP] Putting ST7789 into sleep");

  bus->beginWrite();
  bus->writeCommand(0x10);
  bus->endWrite();

  delay(10);
}
```

ST7789 command `0x10` is Sleep In.

Turning off the backlight alone does not sleep the LCD controller.

### IMU power-down helper

```cpp
static void sleepIMU() {
  Serial.println("[SLEEP] Putting QMI8658 into power-down");

  Wire.beginTransmission(0x6B);
  Wire.write(0x08);
  Wire.write(0x00);
  Wire.endTransmission();

  delay(5);
}
```

This clears the sensor-enable register at the assumed IMU address.

The individual current saving from this command was not isolated. The combined sleep patch was successful.

### Touch controller sleep

The following was also tested:

```cpp
static void sleepTouch() {
  Wire.beginTransmission(0x15);
  Wire.write(0xE5);
  Wire.write(0x03);
  Wire.endTransmission();

  delay(5);
}
```

However, commenting out `sleepTouch()` produced no measurable increase in standby current.

The developer therefore decided to leave the touch controller awake for now, preserving the possibility of future touch-to-wake functionality.

Whether the touch controller autonomously enters a low-power state or the sleep command had no effect was not independently established.

### Current intended sleep sequence

```cpp
setBacklight(false);

sleepLCD();
// sleepTouch();  // Disabled: no measurable standby benefit
sleepIMU();

// Existing RTC GPIO wake configuration

esp_deep_sleep_start();
```

Preserve this optimisation.

Future changes should respect display and I²C task ownership when issuing peripheral shutdown commands. The tested implementation works, but a formal shutdown handshake between tasks has not been established.

### Wake configuration

Currently proven wake source:

- GPIO2 / NEXT button.

- Active LOW.

- EXT0 wake.

- RTC GPIO pull-up configuration.

- RTC GPIO hold configuration.

- Release hold during setup after waking.

Earlier versions occasionally woke immediately after entering sleep. Explicit RTC GPIO configuration addressed the observed behaviour.

Deep sleep causes a fresh firmware boot.

### Future multi-button wake

The ESP32-S3 supports EXT1 wake from multiple RTC-capable GPIOs.

The intended future enhancement is to allow any of the six physical buttons to wake the remote.

This has not been confirmed in the latest working firmware.

Use an active-low EXT1 wake configuration, verify compatibility with the installed ESP32 Arduino core, and preserve RTC pull-ups.

Touch wake is another possible future enhancement. It requires identifying the touch interrupt pin and determining whether it is suitable for deep-sleep wake.

### Charging during deep sleep

The board has a dedicated hardware charging circuit.

Sleeping the ESP32, LCD and IMU should not disable battery charging.

The blue charging indicator is associated with the charging circuit.

The red power indicator remains illuminated during deep sleep. It is believed to be hardwired to the power rail.

The developer is very happy with 0.8 mA standby and does not currently need further hardware modifications to reduce it.

---

## 10. Battery measurement and calibration

### Battery hardware

Current battery:

- 123040 LiPo pouch.

- Nominal 3.7 V.

- Advertised capacity: 1400 mAh.

The developer is considering a larger pouch cell or potentially a cylindrical cell in a future enclosure revision.

### Manufacturer ADC method

The Waveshare battery demo reads GPIO5 and uses:

```cpp
voltage = 3.3 / 4096 * analogValue * 3;
```

The firmware implements the same approach.

### Confirmed calibration error

The original firmware consistently under-reported battery voltage.

Simultaneous multimeter measurements established:

| Condition | Firmware reading | Multimeter |
| - | -: | -: |
| USB connected, charging | 3.85–3.86 V | 4.18 V |
| USB disconnected, rested 30 seconds | 3.70 V | 4.03 V |

The 3.3 V supply rail was separately measured at 3.23 V.

The two battery measurements give a consistent correction factor of approximately 1.087.

### Recommended calibrated multiplier

Replace:

```cpp
#define BAT_MULTIPLIER 3.0f
```

with:

```cpp
#define BAT_MULTIPLIER 3.26f
```

Retain the existing formula:

```cpp
static float readBatteryVolts() {
  uint16_t raw = analogRead(BAT_ADC_PIN);

  return (BAT_ADC_VREF / 4096.0f)
         * (float)raw
         * BAT_MULTIPLIER;
}
```

This correction is calculated from actual measurements.

Verify whether it has already been applied in the latest source.

Further calibration at a lower battery voltage would be useful.

A future alternative is `analogReadMilliVolts()`, which uses ESP32 ADC calibration support. This has not yet been tested in the working firmware.

### Battery polling

- Dedicated battery task.

- Read approximately every 5 seconds.

- Send formatted voltage through the UI queue.

- Display voltage to one decimal place.

- Do not move battery measurement into the fast button path.

### Battery life

The developer observed approximately 11 days of standby with minimal use after the sleep improvements.

However, the theoretical standby life of a genuine 1400 mAh cell at a constant 0.8 mA is approximately 73 days.

This discrepancy remains unresolved.

Potential contributors include:

- Actual battery capacity being lower than advertised.

- Time spent awake.

- The 10-minute inactivity timeout after each interaction.

- Unexpected wake events.

- Battery protection or regulator cutoff.

- Differences between measured and long-term average sleep current.

Do not assume the 11-day result is fully explained by the measured 0.8 mA standby current.

### Desired real-world battery life

The remote should be able to:

1. Run a Sunday church service.

2. Be left uncharged for the entire following week.

3. Reliably run another Sunday service.

This is the practical battery-life acceptance criterion.

---

## 11. Historical failures — avoid repeating these

### Excessive redesign

Several attempts to improve the firmware resulted in substantial architectural changes, regressions and new bugs.

The developer strongly prefers small, isolated changes against the known-good source.

### Blocking button handling

Waiting for a stable press or waiting in a loop for button release caused missed presses.

### Fire-and-forget HTTP

A raw TCP fire-and-forget implementation was tested.

It did not resolve the inconsistent latency and introduced additional uncertainty about command delivery.

The working HTTPClient approach was restored.

### Wi-Fi reconnection loops

Repeated WiFi.begin() calls caused connection errors and poor reliability.

### Display flicker

Continuous full-screen clearing and redrawing caused noticeable flickering.

### FreeRTOS crashes

Earlier battery/UI changes introduced reboot loops, including:

```text
Guru Meditation Error
Double exception
assert failed: xQueueSemaphoreTake
```

Several speculative fixes were attempted, including larger task stacks, static queues and string-copy changes.

The precise original crash cause was not conclusively established.

The developer reverted to a known-good version and subsequently progressed with smaller changes.

Do not reintroduce those speculative rewrites.

### String rendering

Random characters after some status messages were previously observed.

Explicit null termination was added to bounded string copies.

Some earlier status strings also used Unicode ellipses, which may not be supported by the display fonts.

Preserve safe string handling and prefer ASCII status messages where appropriate.

---

## 12. Development philosophy and instructions for coding agents

The current firmware is the product of substantial real-world testing.

Treat the latest working source as the source of truth.

### Mandatory working principles

- Inspect the existing project before making changes.

- Preserve current behaviour unless explicitly asked to change it.

- Make small, targeted patches.

- Avoid unrelated refactoring.

- Explain exactly what changed and why.

- Identify assumptions and unverified hardware details.

- Retain useful serial debugging.

- Do not reduce responsiveness for architectural neatness.

- Do not silently change GPIO assignments, task priorities, timing, queue sizes or HTTP behaviour.

- Do not assume an earlier code snippet is newer than the actual project files.

- Test one significant hardware or firmware change at a time.

The developer enjoys verbose diagnostic logging, provided it does not materially affect performance.

### Recommended version-control practice

Before adding new functionality:

1. Commit the complete known-good firmware.

2. Tag it as a stable baseline.

3. Make each experimental enhancement in a separate commit or branch.

4. Keep hardware measurements alongside firmware changes.

5. Ensure experiments can be reverted easily.

### Regression tests

After any significant change, verify:

- All six physical buttons.

- Rapid NEXT and PREVIOUS presses.

- Alternating NEXT and PREVIOUS rapidly.

- Exactly one intended command per button press.

- No phantom commands during USB connection or reboot.

- Wi-Fi connection and reconnection.

- Accurate slide polling.

- Battery voltage updates.

- Non-flickering display.

- Automatic deep sleep.

- Approximately 0.8 mA standby current.

- Successful wake and reconnection.

- USB firmware upload and Serial Monitor functionality.

---

## 13. Potential future development

These are ideas, not committed requirements.

| Enhancement | Status |
| - | - |
| Multi-button deep-sleep wake | To explore |
| Touchscreen wake | To explore |
| Persistent ProPresenter status stream | Experimental |
| Improved battery ADC calibration | Two-point measurements completed |
| Battery percentage indicator | Possible |
| Larger battery and revised enclosure | Considering |
| Improved real-world standby diagnostics | Worth investigating |
| Presentation name on display | Possible |
| Configurable Wi-Fi and ProPresenter host | Possible |
| Custom PCB | Longer-term possibility |

The project is already usable. New features should build upon that success rather than destabilise it.

---

## 14. Starting a new development session

Read this handover and inspect the complete current source tree.

Identify any differences between this document and the actual firmware before editing.

Do not immediately rewrite or optimise the code.

First establish that the current project can be compiled and uploaded successfully in the new development environment.

The most important outcome is to retain the existing responsiveness, reliability and measured 0.8 mA standby performance while incrementally improving the remote.
