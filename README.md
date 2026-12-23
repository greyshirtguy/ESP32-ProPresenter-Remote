# ESP32-ProPresenter-Remote

Ever since the **ProPresenter API** was announced, I’ve been itching to experiment with a "million ideas".  
One of those ideas was to build a **handheld remote** using the **ESP32**.  

The concept:  
A **compact, tactile controller** with large **Next** / **Previous** buttons, a **small display**, and a few **custom-mappable buttons** (*Clear*, *Up/Down*, *Macro*, etc.). I also wanted to add a **simple on-device menu** for configuration.

---

## The remotes

Each remote is a self-contained Arduino sketch in its own folder.

| Remote | Controls | Display | Good for |
|:--|:--|:--|:--|
| [M5StickC Plus](M5StickCPlus-ProPresenterRemote/) | 3 built-in buttons | Small LCD | Simplest start: off-the-shelf, nothing to solder |
| [Waveshare ESP32-S3-Touch-LCD-2](WaveshareTouchLCD2-ProPresenterRemote/) | 6 physical buttons | 2" 240 × 320 touch LCD | A custom build in a 3D-printed case, with long standby |

All of them control ProPresenter over Wi-Fi using its HTTP API, so enable **Network** in ProPresenter's settings and note the IP address and port.
