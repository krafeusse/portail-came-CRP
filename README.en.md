# CAME ZN7 gate over native CRP, from Home Assistant

[Français](README.md) | **English**

**CRP frames sent and decoded directly by an ESP8266 plugged into the board's
RSE socket: no 002RSE card, no RS485 gateway, no relay on the dry contacts, no
CAME cloud.**

The Wemos D1 mini (ESP8266) running ESPHome talks to the ZN7 board itself: it
builds and checks the frames (checksum, CRC-16), sends commands in the bus idle
gaps, reads state, position, photocells, errors and settings, and writes some
settings with read-back validation.

> [!CAUTION]
> The module shares the link with the
> [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) integration,
> which reaches it through the `serial_proxy` component.

## Contents

- [Architecture](#architecture)
- [Wiring](#wiring)
- [ESPHome firmware](#esphome-firmware)
- [Home Assistant](#home-assistant)
- [CRP protocol as observed on the ZN7](#crp-protocol-as-observed-on-the-zn7)
- [Getting started](#getting-started)
- [Repository layout](#repository-layout)
- [Acknowledgements](#acknowledgements)
- [License](#license)
- [Disclaimer](#disclaimer)

## Architecture

```
ZN7 board ── RSE socket (UART 38400 8N1, 5 V) ── interface board ── D1 mini (ESPHome)
                                                                       │ Wi-Fi, encrypted API
                                                                       ▼
                                             Home Assistant: came_crp integration
                                             + entities published by the firmware
```

The CRP bus is shared: [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) polls the board about every 2 s, and the
firmware fits its own frames (commands, fast reads) into the idle gaps of
that polling.

## Wiring

![RSE socket to D1 mini wiring](english/zn7-rse-d1mini-wiring-magnetometer.png)

Direct wiring, without the 002RSE card, on the 8-way Micro-MaTch socket:

| RSE pin | Connection |
|---|---|
| Board TX (5 V) | R1 1.8 kΩ in series, R2 3.3 kΩ to GND, divider output to D7 (GPIO13, RX): 3.2 V when idle |
| Board RX | Drain of a 2N7000 MOSFET (10 kΩ pull-up to 5 V already on the board), source to GND, gate driven by D8 (GPIO15, TX) through R3 4.7 kΩ; TX inverted in ESPHome |
| VCC 5 V | D1 mini 5V pin |
| GND | D1 mini G pin (common ground with R2 and the MOSFET source) |
| nc, DE, A, B | Not connected |

A 10 kΩ / 20 kΩ divider did not work: the board replies never reached D7. The
GY-271 magnetometer drawn dashed is a planned option, not built yet.

Detailed diagrams: [`english/zn7-rse-d1mini-wiring-magnetometer.html`](english/zn7-rse-d1mini-wiring-magnetometer.html)
(with the magnetometer option) and [`english/zn7-rse-d1mini-wiring.html`](english/zn7-rse-d1mini-wiring.html).

Micro-MaTch plug soldered on the interface board, contact side: each contact
is labelled with the ZN7 board pin it faces once the plug is fitted (top row
on the interface board side).

![Micro-MaTch plug, contact side, pin names](english/rse-plug-contacts.png)

## ESPHome firmware

Main configuration: [`esphome/came-crp.yaml`](esphome/came-crp.yaml)
(D1 mini); ESP32 variant: [`esphome/came-crp-esp32.yaml`](esphome/came-crp-esp32.yaml).
Full technical notes and version history (in French): [`esphome/README.md`](esphome/README.md).

Main features:

- **`serial_proxy` bridge** to [came_crp](https://github.com/MaksymGO/ha-came-crp-integration), which keeps providing the
  manoeuvre counters, the current error and the error history.
- **Command scheduler** (open, close, stop, partial open): frames sent in
  [came_crp](https://github.com/MaksymGO/ha-came-crp-integration)'s idle gaps, checked frames (header checksum, CRC-16 A001, board
  address), dedicated frame counters, acknowledgement awaited, up to 3
  attempts, confirmation by the actual movement, stop takes priority.
- **State and position** read every 250 ms during manoeuvres.
- **Photocells** (CX input) read during every manoeuvre, fast monitoring on
  demand.
- **Board settings read** (30 functions) at boot and on demand.
- **Settings write** restricted to a whitelist (F2, F12, F19, F20, F21, F28,
  F30, F36, F37, F38), allowed for 60 s after turning on an arming switch,
  gate idle only, validated only by a read-back.
- **Board error** (codes E1 to E18) and **probable obstacle**: the ZN7
  reverses on an obstacle without reporting any error, so a stop or reversal
  that no command explains, with the photocells clear, is published as a
  probable obstacle.
- **Human-readable diagnostics**: durations, free / total memory, Wi-Fi
  signal quality, last reboot reason, raw frames published on demand.

## Home Assistant

Gate dashboard: state, position, photocells, commands, arrival and departure
automation settings, and ZN7 board status (current fault, link, number of
operations, last errors) provided by
[came_crp](https://github.com/MaksymGO/ha-came-crp-integration). The
screenshots show the French interface.

![Home Assistant gate dashboard](images/ha-tableau-de-bord.png)

Diagnostics view: module health, Wi-Fi signal quality, duration of full
operations, raw CRP frames (debug mode) and board settings, read only.

![Home Assistant diagnostics view](images/ha-diagnostic.png)

Board settings read by the firmware (functions F1 to F71):

![ZN7 board settings read by the firmware](images/ha-reglages-carte.png)

The module's IP address and the Wi-Fi access point identifier have been
masked.

## CRP protocol as observed on the ZN7

Board tested: ZN7, software 2.6.4.

- **Frame**: `C2 | E0 00 13 05 01 adr cnt sum | L+1 L payload | CRC16 | C3`,
  CRC-16 polynomial A001, big-endian, `DB` escaping.
- **Commands**: `10 02` and `10 03` full open, `10 05` close, `10 04`
  partial open, `01` stop. `10 81` is acknowledged but ignored, so an
  acknowledgement does not prove execution.
- **State** `03 00 01 SS PP`: SS is 10 open, 11 closed, 12 partially open,
  13 stopped, 20 opening, 21 closing; PP is the position in % (0x64 = open).
- **Safety inputs** `03 00 06 WW RR BB`: bit 1 of WW = CX photocells cut.
- **Registers**: read `20 00 RR`, write `21 00 RR VV` (reply `03 02 21 00`).
  Register 2 (F2) holds an internal code: 0, 2, 3, 4, 5, 8, 9 mean off, C1,
  C2, C3, C4, C7, C8.
- **Bus behaviour**: when two frames arrive back to back, only the last one
  is processed; a burst of stop frames once locked the board's CRP link until
  a power cut.

## Getting started

1. Copy `esphome/secrets.example.yaml` to `esphome/secrets.yaml` and fill in
   the values (this file is excluded from git).
2. Build and flash: `esphome run esphome/came-crp.yaml`.
3. Add the module to Home Assistant (ESPHome integration), then install
   [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) and set it up on the "Bus CRP portail" serial port, 38400 baud,
   address 1.

## Repository layout

| Path | Contents |
|---|---|
| `esphome/` | ESPHome firmware (YAML and C++ headers), secrets template, technical README |
| `english/` | Wiring diagram in English (HTML and images) |
| `raccordement-rse-d1mini.html`, `raccordement-avec-magnetometre.png` | Wiring diagram (French) |
| `images/` | Photo of the RSE plug with pin names (French labels), Home Assistant screenshots |
| `LICENSE` | MIT license |

## Acknowledgements

- **goblinmaks** ([MaksymGO](https://github.com/MaksymGO)), author of the
  [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) integration,
  without which this project would not exist, and for the discussions on the
  [Home Assistant forum thread](https://community.home-assistant.io/t/came-za3-gate-controller-with-esphome/196749).
- **Barus93**, for the annotated RSE socket pinout and the voltage divider
  circuit (1.8 kΩ / 3.3 kΩ) shared on the same thread.

## License

Code and documentation under the MIT license (see [`LICENSE`](LICENSE)). No
CAME document, firmware or data file is redistributed here.

## Disclaimer

> [!CAUTION]
> Personal/hobby project, not affiliated with CAME. Board settings affect the
> gate's safety (forces, photocells, obstacle reversal): any change is made at
> the installer's own risk.
