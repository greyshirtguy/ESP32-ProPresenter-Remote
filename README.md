# ESP32-ProPresenter-Remote

Ever since the **ProPresenter API** was announced, I’ve been itching to experiment with a "million ideas".  
One of those ideas was to build a **handheld remote** using the **ESP32**.  

The concept:  
A **compact, tactile controller** with large **Next** / **Previous** buttons, a **small display**, and a few **custom-mappable buttons** (*Clear*, *Up/Down*, *Macro*, etc.). I also wanted to add a **simple on-device menu** for configuration.

---

## The remotes

Each remote is a self-contained Arduino sketch in its own folder.

| Preview | Remote | Controls | Display | Good for |
|:--:|:--|:--|:--|:--|
| [<img src="images/m5stickc-plus.png" height="180" alt="M5StickC Plus in a white battery case">](images/m5stickc-plus.png) | [M5StickC Plus](M5StickCPlus-ProPresenterRemote/) | 3 built-in buttons | Small LCD | An off-the-shelf build with no soldering. The standard white battery case doubles as a comfortable grip. |
| [<img src="images/waveshare-touch-lcd-2.png" height="180" alt="Waveshare in a black 3D-printed case with six buttons">](images/waveshare-touch-lcd-2.png) | [Waveshare ESP32-S3-Touch-LCD-2](WaveshareTouchLCD2-ProPresenterRemote/) | 6 physical buttons | 2" 240 × 320 touch LCD | A custom build with long standby time. The black 3D-printed case houses all six buttons. |

All of them control ProPresenter over Wi-Fi using its HTTP API, so enable **Network** in ProPresenter's settings and note the IP address and port.
