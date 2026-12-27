# Mossglen

A slow-burn, Playdate-inspired 1-bit solarpunk desk village for the **Elecrow CrowPanel 4.2" ESP32-S3 E-Paper HMI (400×300)**.

- **Architecture & Roadmap:** [Mossglen Project Plan (Google Doc)](https://docs.google.com/document/d/1vHJ4Q_TXtymQPpEiWjkOZf66-XSiYxmhuvmnFTa-bXI/edit)

## Repository Structure

```text
mossglen/
├── firmware/           # PlatformIO ESP32-S3 firmware (GxEPD2 + LittleFS + USB test console)
│   ├── platformio.ini
│   ├── include/pins.h  # Verified CrowPanel 4.2" GPIO pinout
│   └── src/main.cpp    # Hardware bring-up smoke test & serial console
└── tools/
    └── serial_console.py  # Local USB serial test runner
```

## Hardware Pinout (CrowPanel 4.2" ESP32-S3)

| Subsystem | GPIO Pins | Notes |
| --- | --- | --- |
| E-Paper Power Rail | `IO7` | Active HIGH — must be driven HIGH before SPI init |
| E-Paper SPI | `CLK=IO12`, `MOSI=IO11`, `CS=IO45`, `DC=IO46`, `RST=IO47`, `BUSY=IO48` | 400×300 B&W (`GxEPD2_420_GDEY042T81` default) |
| 3-Way Rotary Switch | `UP=IO6`, `CLICK=IO5`, `DOWN=IO4` | Active-low with internal pull-ups |
| Buttons | `MENU=IO2`, `EXIT=IO1` | Active-low with internal pull-ups |
| microSD (SPI) | `IO39`, `IO40`, `IO13`, `IO10` | Reserved for expansion |

## Quick Start (Local Build & Flash)

1. Install PlatformIO and `pyserial`:
   ```bash
   pip install platformio pyserial
   ```
2. Build and flash over USB:
   ```bash
   cd firmware
   pio run -t upload --upload-port /dev/cu.usbserial-120
   ```
3. Monitor serial output & send test commands (`help`, `status`, `refresh`, `test`):
   ```bash
   pio device monitor -b 115200 -p /dev/cu.usbserial-120
   ```
   Or send one-shot commands via Python:
   ```bash
   python3 tools/serial_console.py --port /dev/cu.usbserial-120 --cmd status
   ```
