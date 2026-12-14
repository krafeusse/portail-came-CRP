# ESPHome gateway for the CAME ZN7 gate

[Français](README.md) | **English**

ESPHome firmware that exposes the serial link of the ZN7 board's RSE socket to
Home Assistant through the `serial_proxy` component (experimental). The
[`came_crp`](https://github.com/MaksymGO/ha-came-crp-integration) integration then opens this port to talk CRP with the board.

Entity names in the firmware are in French; they are quoted below with an
English translation in parentheses.

## Module web server

Page of the built-in web server (ESPHome version 3, protected by a username
and password): commands, state, editable settings, diagnostics and frame
log. The access point MAC address is masked.

![Module web server](images/serveur-web.png)

## Dependencies

- **Home Assistant integration [came_crp](https://github.com/MaksymGO/ha-came-crp-integration)**
  (HACS), version 0.7.0 used. It opens the serial port exposed by the module
  and provides the manoeuvre counters, the current error and the error
  history. The firmware shares the bus with it and times its frames on its
  polling; without it, the firmware falls back to keep-alive reading (state
  and photocells every 5 s) and commands still work.
- **ESPHome 2026.11.2**, with the `serial_proxy` component (experimental).

## Files

- `came-crp.yaml`: ESP8266 test module (ESP8266EX, 4 MB, FTDI USB adapter).
  Gate UART on GPIO15 (TX, inverted) and GPIO13 (RX), log on GPIO2.
- `came-crp-esp32.yaml`: ESP32 variant (DevKit), UART on GPIO17 (TX, inverted)
  and GPIO16 (RX). For an ESP32-C3 SuperMini: GPIO21 and GPIO20.
- `came_crp_commande.h`: scheduler for the frames sent by the module on the
  bus shared with [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) (see "Commands and state reading" below).
- `came_crp_trame.h`: CRP frame building (header, checksum, CRC-16 A001,
  escaping) and the module's own frame counter (starting at 0x80).
- `came_crp_affichage.h`: human-readable formatting (durations, sizes,
  memory, Wi-Fi signal).
- `secrets.example.yaml`: template to copy to `secrets.yaml` (Wi-Fi, API
  encryption key `api_cle`, passwords). `secrets.yaml` stays local and is
  excluded from git.

Gate-side wiring: see `../english/zn7-rse-d1mini-wiring-magnetometer.html`
(detailed diagram, magnetometer option included) and
`../english/zn7-rse-d1mini-wiring.html`.

## Commands and state reading (came_crp_commande.h)

The module shares the CRP link with the [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) integration, which polls the
board in bursts of about 190 ms every 2.0 s (03 01, 03 03, 03 12, 03 13, then
03 06; registers 20 00 RR every 300 s right after). Findings that drove the
design:

- two frames back to back: the board only processes the last one (12/12
  18:28); a frame with the same counter as the previous one seems to be
  ignored (one case, 22:42:19);
- serial_proxy only reads the UART while [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) is subscribed: without it,
  no received byte is seen at all;
- replies often show up in two pieces in the `uart: debug` sniffer: most
  likely an effect of its 10 ms delay, shorter than ESPHome's 16 ms loop
  period (and not pauses from the board, which was the first, wrong guess);
- the board's CRP link locked up after a burst of stop frames (12/12 15:25)
  and only came back after a power cut.

How it works (since version 20261212-5):

1. **Per-byte timestamps**: per-byte UART callback set up in `on_boot`
   (transmit on write, receive on read), without the sniffer's delay. Frames
   are rebuilt from C2 to C3, then **checked** (header checksum, CRC-16 A001,
   board address) before use.
2. **[came_crp](https://github.com/MaksymGO/ha-came-crp-integration) idle gaps**: a frame is sent only once [came_crp](https://github.com/MaksymGO/ha-came-crp-integration)'s last request
   has been answered (same counter) and the line is silent, from 60 ms after
   that reply up to 2.0 s minus the cycle duration minus 250 ms (1300 ms at
   most). [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) absent for 5 s: 100 ms of silence is enough.
3. **Commands** (Ouverture (open), Fermeture (close), Arrêt (stop), Ouverture
   piéton (partial open)): one-command queue, identical press ignored, a
   different command takes priority; acknowledgement (same counter and echo)
   awaited for 400 ms, the acknowledgement of any attempt is accepted; up to
   3 attempts, each after a new burst; also successful when a state reply
   shows the requested movement; stop is also sent after 100 ms of silence if
   no burst is expected within 150 ms.
4. **Frame counters**: [came_crp](https://github.com/MaksymGO/ha-came-crp-integration)'s last counter + 0x80 + rank.
5. **Fast reading** (03 01 every 250 ms) during manoeuvres and for 3 s after
   a command; suspended after 3 reads without reply and beyond 90 s of
   movement; state "Inconnu" (unknown) after 10 s without a state reply.
6. **Fallback reading**: bytes left unread for 300 ms (nobody subscribed),
   then 20 ms: the firmware reads the UART itself.
7. **Keep-alive reading** without [came_crp](https://github.com/MaksymGO/ha-came-crp-integration): state (03 01) and safety inputs
   (03 06) alternately every 5 s.
8. **Photocells**: CX input read in every 03 00 06 reply; **fast
   monitoring** on demand ("Surveillance rapide des cellules" switch, 03 06
   about every 250 ms, 5 min at most, alternating with state reads during
   manoeuvres).
9. **Settings read** ("Lire les réglages" (read settings) button, and 20 s
   after each boot, 30 registers from CRPServices) and **INFORMATION
   request** ("Interroger la carte" (query the board) button) through the same
   scheduler, gate idle only.
10. **Settings write** (since version 20261213-7): F2, F12, F19, F20, F21,
   F28, F30, F36, F37 and F38 only, through the entities of the same name,
   within 60 s after turning on "Autoriser l'écriture des réglages" (allow
   settings write). Gate idle, state read after the pre-write read; a single
   `21 00 RR VV` write, validated only by a read-back. The entities only show
   the value read from the board (unknown before the first read).
11. **Board error** (since version 20261213-8): `03 00 03 EE` decoded in
   every reply, [came_crp](https://github.com/MaksymGO/ha-came-crp-integration)'s included, codes E1 to E18 from the manual (E9 /
   E10 obstacle while closing / opening, E11 too many obstacles). After a stop
   or reversal not caused by a module command, two `03 03` reads (at once,
   then 1.5 s later).
12. **Probable obstacle** (since version 20261213-9): the ZN7 does not
   report a simple obstacle over CRP (test of 13/12 18:04: reversal, error
   stayed at 0). A stop or reversal during travel that no recent module
   command explains, with the photocells clear during the manoeuvre, is
   published as "Obstacle probable". A remote-control press during a
   manoeuvre leaves the same trace.
13. **State category probe** (diagnostic button, since version
   20261213-10): reads `03 00` to `03 1F` one by one, gate idle; each reply
   payload is published in "Réglage lu" (setting read). Result on 13/12: only
   `03 05` is a new category (`03 00 05 00 00 01`).
14. **Test monitoring of `03 00` and `03 05`** (switch, 10 min at most,
   since version 20261213-11): read about every 0.5 s at rest and every other
   read during manoeuvres; each change is published in "Réglage lu", to look
   for a trace of an obstacle or of a remote-control press.

Entities published in Home Assistant (displayed names):

| Group | Entities |
|---|---|
| Commands | Buttons Ouverture (open), Fermeture (close), Arrêt (stop), Ouverture piéton (partial open); "Dernière commande" (last command) sensor: sending, accepted with movement confirmed, accepted without movement, refused by the board (code XX), no reply after 3 attempts |
| State | "État" (state: open, closed, partially open, stopped, opening, closing, partial opening, unknown); "Position" in % (0 closed, 100 open); "Carte portail répond" (board responding) |
| Safety | "Cellules" (photocells: beam cut or clear); "Surveillance rapide des cellules" (fast photocell monitoring) switch; "Défaut de la carte" (board error); "Obstacle probable" (probable obstacle) |
| Settings | "Lire les réglages" (read settings) button; "Réglage lu" (setting read) sensor: one state per register then a summary, write results; selects F2, F12 and numbers F19, F20, F21, F28, F30, F36, F37, F38; "Autoriser l'écriture des réglages" (allow settings write, 60 s) switch |
| Diagnostics | Firmware version, reboot reason, uptime, available memory (free / total), Wi-Fi quality, Wi-Fi access point, data sent and received; buttons "Interroger la carte" (query the board), "Sonder les catégories d'état" (probe state categories), "Redémarrer" (restart); switches "Trames vers HA (debug)" (frames to HA: raw "Dernier paquet ◀ RX / ▶ TX" packets, off by default) and "Surveillance 03 00 / 03 05 (essai)" (test monitoring) |

Offline validation: C++ test benches (capture replay, simulated replies) and a
bus simulator, before each release.

## Version history

Format YYYYMMDD-n: n-th firmware flashed that day. Versions before
20261212-5 were numbered afterwards.

| Version | Flashed | Changes |
|---|---|---|
| 20261213-11 | 13/12 | "Surveillance 03 00 / 03 05 (essai)" switch (10 min at most), changes published in "Réglage lu" |
| 20261213-10 | 13/12 | "Sonder les catégories d'état" button (reads `03 00` to `03 1F`, gate idle): only `03 05` is new |
| 20261213-9 | 13/12 | "Obstacle probable" sensor: stop or reversal that no recent module command explains, photocells clear during the manoeuvre (the ZN7 does not report simple obstacles, test of 13/12 18:04) |
| 20261213-8 | 13/12 | "Défaut de la carte" sensor (03 00 03 reply, labels E1 to E18, including E9 / E10 obstacle and E11); two 03 03 reads after a stop or reversal not caused by a module command |
| 20261213-7 | 13/12 | Writing settings F2, F12, F19, F20, F21, F28, F30, F36, F37, F38 from HA (editable entities, "Autoriser l'écriture des réglages" switch valid for 60 s): gate idle, read before write, single `21 00 RR VV` write, validation by read-back; settings read at boot; 10 03 and 10 81 test buttons removed; human-readable diagnostics (free / total memory, Wi-Fi signal bars, raw values hidden or moved to the bottom of the page) |
| 20261213-6 | 13/12 | "Ouverture 10 03 (test)" button (CRPServices "opentotal" command, used by [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) 0.9.0-beta.1), confirmed as an open; test requested by the [came_crp](https://github.com/MaksymGO/ha-came-crp-integration) author |
| 20261213-5 | 13/12 | Photocells read during every manoeuvre, whatever started it (one 03 06 read out of three, the first one as soon as movement starts): false alert of 13/12 10:05 |
| 20261213-4 | 13/12 | Fast photocell monitoring (switch driven by HA, 03 06 every 250 ms, 5 min at most) for automatic closing after the car has passed |
| 20261213-3 | 13/12 | Short labels (web server): "Trames vers HA (debug)", "Cause du redémarrage"; real reboot reason (OTA, Restart button, otherwise the chip's reason translated) |
| 20261213-2 | 13/12 | Switch renamed "Transmettre les trames vers HA (debug)" |
| 20261213-1 | 13/12 | Version shown at the top of the web server ("Firmware 20261213-1" section) |
| 20261212-5 | 12/12 23:56 | Audit fixes: per-byte timestamps, CRC check, gap aligned on the reply to [came_crp](https://github.com/MaksymGO/ha-came-crp-integration), offset counters, acknowledgement of any attempt, stop priority, bounded fast reading, fallback and keep-alive reading without [came_crp](https://github.com/MaksymGO/ha-came-crp-integration), serial log off, frames published on demand; settings read; "Interroger la carte" through the scheduler; version published |
| 20261212-4 | 12/12 22:49 | Photocells published by the module |
| 20261212-3 | 12/12 22:45 | Frame rebuilding, fast state reading, State and Position sensors |
| 20261212-2 | 12/12 18:51 | Buttons renamed without "(test)" |
| 20261212-1 | 12/12 18:39 | Reliable commands ([came_crp](https://github.com/MaksymGO/ha-came-crp-integration) gaps, acknowledgement, 3 attempts, movement confirmation), Last command sensor |
| earlier | 08 to 12/12 | serial_proxy gateway, link sniffer, test buttons, 1.8 kΩ / 3.3 kΩ divider (12/12) |

