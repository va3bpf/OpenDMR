# OpenDMR 0.13.13 — pre-release draft

This experimental build combines the official 0.12.8 improvements with the NXDN work from the mvisions experimental
line. It is intended for review and testing before a final release.

## Changes

- NXDN: correct the receive-only EHR scrambler alignment by positioning the 15-bit LFSR stream from the SACCH
  superframe and checking the received cipher and key ID.
- Encryption status: show the key icon for encrypted DMR, P25, NXDN and M17 reception when the firmware can identify
  it. NXDN also shows it when its channel scrambler is configured. D-STAR's framing scrambler is not voice encryption.
- P25 Dual Watch: show control-channel NAC / hold state, the received talk group and RSSI on the control channel.
- Scanning: add a channel priority flag and periodic priority checks in zone and VFO scans.
- Talk-group selection: show “None” when a receive group list has no selected group and refuse PTT until a group is
  selected; the existing transmit fallback is no longer used in that case.

## Pre-release status

- The firmware binaries (opendmr.bin, opendmr_BFUV32.bin, opendmr.elf) were built in the work copy with the C-SKY
  toolchain (csky-gnu-win64) and GNU Make 4.4.1; they have not been tested on a radio.
- The p25-core sources are present in the work copy.
- The bundled CPS is **CPS 13.14**, published separately as the `v13.14-pre` pre-release of `mvisions/opendmr-cps`.
  It includes the per-channel NXDN scrambler settings, the `NXDN AES-128` / `NXDN AES-256` channel modes and their
  key table, P25 channel/scan controls, D-STAR, the `AM` / `USB` / `LSB` modes and the scan-priority flag (byte 50
  bit 0x04, `#548`). Firmware-only changes (the P25 dual-watch display fields and the encryption status icon) need
  no CPS control.
- The CPS can program NXDN AES keys, but this firmware build only decodes the NXDN Type-1 scrambler; AES voice
  decoding is not in these binaries. PTT stays in clear for every mode; no encrypted transmission is claimed. Use
  test keys only.
- The English language table (tools/text/languages/en.json) includes the new strings (TEXT_SCAN_PRIORITY,
  TEXT_NO_TG_SELECTED); other language packs were not updated.
