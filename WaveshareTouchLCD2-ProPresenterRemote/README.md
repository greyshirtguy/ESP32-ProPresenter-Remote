# Waveshare ESP32-S3-Touch-LCD-2 ProPresenter Remote

[← All remotes](../README.md)

A battery-powered handheld remote with six physical buttons, built on the [Waveshare ESP32-S3-Touch-LCD-2](https://docs.waveshare.com/ESP32-S3-Touch-LCD-2). It goes into deep sleep after 7 minutes without use. Press **Next** to wake it.

## Ember display

<p align="center">
  <img src="../images/ember-display.png" width="240" height="320" alt="Ember showing slide 12 of 20 with the orange ACTIVE badge beside Amazing Grace and Closing Prayer in focus">
  <br>
  <em>Next and Previous still control Amazing Grace while Closing Prayer is selected on the Mac.</em>
</p>

The large number is the current slide. When ProPresenter returns a valid `total_cues` in `/v1/presentation/slide_index`, the display also shows the total and an orange progress bar. Both disappear when the total is unavailable. The remote uses the same 250 ms poll for both values.

Tap the Remote logo or label, Wi-Fi icon or battery icon in the top bar to view connection details. Tap the large number to jump to an active slide or the bottom title to browse the playlist. Tap the header or battery row to return. The battery percentage is a rough voltage estimate between 3.3 and 4.2 V. Charging affects the reading. The top title shows the active presentation and the bottom title shows focus. Longer names scroll after a short pause. The blue up and down buttons browse presentations without firing cues. When a playlist item is active and focus has moved to the library or another playlist, the remote restores the active item before browsing. The number and progress bar still describe the active slide, which can belong to a different presentation.

The remote reads `/v1/presentation/focused` in a separate task every 1.5 seconds and after either blue button. A missing name leaves the footer blank. The display supports up to 191 printable ASCII characters, with unsupported characters shown as `?`.

The renderer sends completed 16-row strips to the LCD, updating only changed regions. The generated Arimo Bold glyphs in `EmberFonts.h` are covered by [the SIL Open Font License](extras/Arimo-OFL.txt). To regenerate, install Pillow and run `python3 extras/fonts.py /path/to/Arimo.ttf` with [the variable font](https://github.com/google/fonts/tree/main/ofl/arimo).

## Slide and playlist controls

Tap the **ACTIVE** or **FOCUS** badge to choose what the physical Next and Previous buttons control. The filled badge with an arrow marks the target. Changing modes does not trigger a slide. The buttons pause while the chooser is open.

- **Stay active** (orange) is the default after startup, deep sleep or a lost connection. Next and Previous step through the active presentation even when another presentation is selected on the Mac. They stop at the boundaries.
- **Follow focus** (blue) uses the current selection in ProPresenter. Next and Previous can switch the output to a different song, including one selected in the library. The displayed focus name can lag the Mac by a poll interval.
- **Start focused from slide 1** sends a one-time trigger and keeps the existing mode. The remote checks the presentation UUID again before sending. Different playlist occurrences of the same presentation share that UUID. Use the playlist picker when the precise occurrence matters.
- The large number, progress bar and keypad always refer to the active presentation.
- [ProPresenter 21.4 navigation tests](API-NAVIGATION.md) explain why the remote avoids the global next and previous commands.

- Tap the **slide number**, enter a number from 1 to the displayed total and tap **Go**. This changes the active presentation output. The remote checks the active presentation ID and total again before sending the command. No keypad is offered without a valid total.
- Tap the **presentation name** to browse the active presentation playlist. When no playlist item is active, the picker uses the focused playlist. Select a row and tap **Trigger** to start that item in its playlist. This changes output. After triggering, the remote checks the active item and brings that playlist entry into view. If focus cannot be confirmed, check ProPresenter before trying again. The picker shows up to 96 visible presentations, with an orange marker for the focused item. Display numbers start at 1. The API uses the original zero-based playlist position, counting headers and hidden rows. Before sending the trigger the remote checks that the same playlist entry still occupies that position. Reopen the picker if the list changed.
- **Back** cancels. The six physical controls pause while either selector is open. Close the selector to resume live updates.

## Choose Wi-Fi and ProPresenter

Tap the Remote label or a status icon in the top bar, even while disconnected. Select either of the first two rows on the connection screen. The six physical buttons pause while the picker or keyboard is open. Use **Back** to leave setup.

1. **Wi-Fi** scans for 2.4 GHz networks. Choose a network, type the password and tap **Join**. Confirm an open network without entering a password. Use **Other Wi-Fi** to type a hidden SSID. The lower-left keyboard button cycles between lowercase, uppercase and two symbol layouts. **sp** inserts a space.
2. After a successful join the remote restarts. A new SSID opens discovery once connected. A known SSID restores its own saved server. A failed join keeps the previous saved settings.
3. **ProPresenter** lists Bonjour advertisements for `_proapiv1ws._tcp`. Select an instance and tap **Test**. The remote checks the HTTP API on the advertised port. Enable Network in ProPresenter. The separate Remote feature is unnecessary.
4. If discovery finds nothing, use **Manual** and enter an IPv4 address or hostname with the actual port, for example `192.168.1.100:50001`. Omitting the port selects 50001. The server must be reachable from this Wi-Fi network.
5. A successful test saves the endpoint and restarts the remote. Discovery saves the resolved IPv4 address. If it changes, reopen the picker and select the server again.

The ESP32 stores up to eight Wi-Fi profiles by exact SSID, each with its own password and ProPresenter host and port. Configure home and church once each. The remote tries the preferred network directly and scans for another saved network if it cannot connect after 8.5 seconds. It stays on an established Wi-Fi connection even when ProPresenter is offline. It never joins a previously unknown network automatically.

The original single configuration and optional compiled defaults seed the list on upgrade. Saving a ninth network replaces the least recently saved entry. Stored profiles override compiled defaults. Two venues with the same SSID share one profile.

Treat the board, flash dumps and preconfigured firmware as sensitive. Use trusted networks. The remote uses plain HTTP and does not support captive portal sign-in, enterprise credentials or 5 GHz-only access points. The keyboard covers printable ASCII.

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
4. Optional preconfiguration: copy `secrets.example.h` to `secrets.h` and edit the copy. Git ignores it. Without this file, a new device starts in Wi-Fi setup.
5. Select the **ESP32S3 Dev Module** board and set **USB CDC On Boot: Enabled**. Leave the other options at their defaults.
6. Upload.

On a Mac with Arduino IDE 2 installed, `./build.sh` compiles with the same settings, and `./build.sh /dev/cu.usbmodemXXXX` also uploads.

If the board stops appearing over USB, hold **BOOT**, tap **RESET**, release **BOOT**, then upload again.

## Background

[HANDOVER.md](HANDOVER.md) records the design decisions, power measurements and failed experiments. Read it before changing the firmware.
