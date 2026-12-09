# p1-meter-v3

New redesign of the SmartMeter DIY (P1 meter kit) around an ESP32-C3 (LOLIN C3 Mini).
The repository has three clearly separated parts:

| Directory | Contents |
|---|---|
| [`hardware/`](hardware/) | Printed circuit board (KiCad), Gerbers, bill of materials, design notes, verification and simulation. |
| [`enclosure/`](enclosure/) | Enclosure: complete redesign (still to do). |
| [`firmware/`](firmware/) | ESP32-C3 firmware (`firmware/sm-esp32c3`, Arduino/PlatformIO) and the web flasher (releases: [CHANGELOG](CHANGELOG.md)). |

## Flash the firmware

Flash a LOLIN C3 Mini from your browser over USB-C, without installing any tools:
**<https://avanseti.github.io/p1-meter-v3/>** (Chrome or Edge on a desktop or Android; the page always
offers the newest release). Releases, release notes and signatures are on the
[releases page](https://github.com/AvansETI/p1-meter-v3/releases); how the site is built is described in
[`firmware/sm-esp32c3/README.md`](firmware/sm-esp32c3/README.md).

## Status

- **Firmware**: `firmware/sm-esp32c3` V2.1 for the v3 kits (LOLIN C3 Mini). See `firmware/sm-esp32c3/README.md`.
- **Hardware v3.1.1**: current design (own 3V3 regulator, lying C1, status via the LED on the LOLIN). Board, Gerbers, BOM, design notes and
  verification in [`hardware/`](hardware/README.md). Ready for a prototype order, not built or measured yet.
- **Hardware v3.0**: the first proof of concept (board ordered 2026-11-10). Its design files were removed to avoid confusion with v3.1.1;
  they are in the git history (`main` at commit `3e2d0ad`).

## License

Apache License 2.0, see [LICENSE](LICENSE) and [NOTICE](NOTICE). The licenses of the components used are listed in
[THIRD-PARTY-LICENSES.md](THIRD-PARTY-LICENSES.md).
