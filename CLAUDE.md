# ESP32 ProPresenter remotes

One self-contained Arduino sketch per folder, each for a different board. The repo is public: never commit `secrets.h`, Wi-Fi details or other credentials.

## WaveshareTouchLCD2-ProPresenterRemote

- Read `WaveshareTouchLCD2-ProPresenterRemote/HANDOVER.md` before changing firmware. The corrections table at its top and the source take precedence over the rest.
- Button responsiveness and reliable command delivery come before features and tidiness. Make small, targeted patches, one significant change at a time.
- Do not change GPIOs, task priorities, timing, queue sizes or HTTP behaviour without saying so.
- Build with `WaveshareTouchLCD2-ProPresenterRemote/build.sh`; pass a serial port to upload.
- A successful build proves nothing about latency, sleep current or wake. Those need testing on the device; the checklist is in section 12 of the handover.
