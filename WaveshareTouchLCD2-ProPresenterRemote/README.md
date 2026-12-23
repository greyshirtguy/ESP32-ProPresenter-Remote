# Waveshare ESP32-S3-Touch-LCD-2 ProPresenter Remote

[← All remotes](../README.md)

A battery-powered handheld remote with six physical buttons, built on the [Waveshare ESP32-S3-Touch-LCD-2](https://docs.waveshare.com/ESP32-S3-Touch-LCD-2). It goes into deep sleep after 7 minutes without use. Press **Next** to wake it.

## Ember display

The large number is the current slide. When ProPresenter returns a valid `total_cues` in `/v1/presentation/slide_index`, the display also shows the total and an orange progress bar. Both disappear when the total is unavailable. The remote uses the same 250 ms poll for both values.

Tap the screen to view Wi-Fi, server and battery details. Tap again to return. The battery percentage is a rough voltage estimate between 3.3 and 4.2 V. Charging affects the reading. The footer shows the focused presentation name. Longer names scroll after a short pause. The blue up and down buttons move focus to the previous and next presentations. The number and progress bar still describe the active slide, which can belong to a different presentation.

The remote reads `/v1/presentation/focused` in a separate task every 1.5 seconds and after either blue button. A missing name leaves the footer blank. The display supports up to 191 printable ASCII characters, with unsupported characters shown as `?`.

The renderer sends completed 16-row strips to the LCD, updating only changed regions. The generated Arimo Bold glyphs in `EmberFonts.h` are covered by [the SIL Open Font License](extras/Arimo-OFL.txt). To regenerate, install Pillow and run `python3 extras/fonts.py /path/to/Arimo.ttf` with [the variable font](https://github.com/google/fonts/tree/main/ofl/arimo).

## Buttons

Wire each button between its GPIO and ground. The firmware enables the internal pull-ups.

| Button | GPIO |
|:--|--:|
| Next slide | 2 |
| Previous slide | 6 |
| Clear slide | 18 |
| Clear all | 21 |
| Focus previous presentation | 7 |
| Focus next presentation | 14 |

Avoid GPIO 19 and 20 (USB) and GPIO 17 (reads permanently low on this board). **Clear all** triggers a ProPresenter clear group named `Clear All`, so that group needs to exist.

## Setup

1. Install the **esp32** board package by Espressif (built with 3.3.5).
2. Install the libraries **GFX Library for Arduino** (1.6.3) and **Arduino_JSON** (0.2.0).
3. Copy the `bsp_cst816` touch library from Waveshare's ESP32-S3-Touch-LCD-2 demo download into your Arduino `libraries` folder. It isn't in the Library Manager.
4. Copy `secrets.example.h` to `secrets.h` and fill in your Wi-Fi and ProPresenter details. Git ignores `secrets.h`.
5. Select the **ESP32S3 Dev Module** board and set **USB CDC On Boot: Enabled**. Leave the other options at their defaults.
6. Upload.

On a Mac with Arduino IDE 2 installed, `./build.sh` compiles with the same settings, and `./build.sh /dev/cu.usbmodemXXXX` also uploads.

If the board stops appearing over USB, hold **BOOT**, tap **RESET**, release **BOOT**, then upload again.

## Background

[HANDOVER.md](HANDOVER.md) records the design decisions, power measurements and failed experiments. Read it before changing the firmware.
