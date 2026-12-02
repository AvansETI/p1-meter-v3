# p1-meter-v3

New redesign of the SmartMeter DIY (P1 meter kit) around an ESP32-C3 (LOLIN C3 Mini).
The repository has three clearly separated parts:

| Directory | Contents |
|---|---|
| [`hardware/`](hardware/) | Printed circuit board, power supply design and simulations, bill of materials, enclosure, assembly guide. |
| [`enclosure/`](enclosure/) | Enclosure: complete redesign (the old design is only kept in `enclosure/legacy/`). |
| [`firmware/`](firmware/) | ESP32-C3 firmware (`firmware/sm-esp32c3`, Arduino/PlatformIO) and the web flasher. |

## Status

- **Firmware**: `firmware/sm-esp32c3` V2.0 for the v3 kit (LOLIN C3 Mini). See `firmware/sm-esp32c3/README.md`.
- **Hardware v3**: recovered design files in `hardware/` (design document, BOM, assembly guide, scripts).
  The KiCad board file, Gerbers and the final enclosure are not part of the recovered set.
- **Hardware v3.1 (in progress)**: redesign of the power supply so that the ESP is fed through the 3V3 pin from its own
  low-dropout regulator (fixes the USB-only start-up caused by the 10 000 uF buffer capacitor on VBUS).
  Notes, simulations and concept schematic: [`hardware/notes/v3.1/`](hardware/notes/v3.1/README.md).
