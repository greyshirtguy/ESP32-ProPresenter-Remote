# Waveshare ESP32-S3-Touch-LCD-2 ProPresenter Remote

[← All remotes](../README.md)

A battery-powered handheld remote with six physical buttons, built on the [Waveshare ESP32-S3-Touch-LCD-2](https://docs.waveshare.com/ESP32-S3-Touch-LCD-2). It shows the current slide number, Wi-Fi state and battery voltage, and goes into deep sleep after 7 minutes without use. Press **Next** to wake it.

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
