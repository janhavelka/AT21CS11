# Changelog

All notable changes are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses
[Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added

- Packaged a native ESP-IDF component and the single-device CLI for ESP32-S2
  and ESP32-S3. The component requires ESP-IDF 6.0.1 or later. The example
  uses USB CDC on S2 and USB Serial/JTAG on S3. An AT21CS01 Standard-Speed
  segment can mask interrupts for up to about 5.8 ms. [Integration guide](docs/ESP_IDF.md)
- Added CI builds for both targets using ESP-IDF 6.0.1, the only SDK version
  tested for the native component. CI builds the CLI from the checkout and a
  checksum-verified archive, and checks Backend IRAM placement in the CLI and
  in smoke builds with power management off and on. Testing the native shell
  on hardware and measuring its stack usage remain open.

### Changed

- Arduino and ESP-IDF now share one ESP32 Backend. Both single-device
  shells use the same 14 commands and hot-plug policy. Arduino command
  syntax and line endings are unchanged.
- Unified author, copyright and contact metadata for THYMOS Solution s.r.o.
  and Jan Havelka (info@thymos.cz).

### Fixed

- Security Lock and ROM-zone checks could report protection after a chip
  disconnected. The Driver now returns `INDETERMINATE` if it cannot confirm
  the detected part type after a protected answer or if Stop fails after a
  Check Lock memory-address NACK. A failed precheck prevents programming.
  A failed postcheck preserves `ACCEPTED`.
- Example 01 now decodes the part and silicon revision from the same
  `manufacturer` response as the raw ID. The Driver's cached identity stays
  unchanged.
- In both examples, a failed manual `probe` immediately marks the selected
  wire's serial number stale. The last known bytes, automatic probe history
  and polling deadline are preserved.
- Enabled non-blocking CLI input on ESP32-S3 by installing the USB Serial/JTAG
  receive driver. ESP32-S2 initializes its CDC read lock before the CLI starts
  and preserves the first input byte.
- Preserved the packaged component manifest's committed bytes on Windows.
  Native component exports exclude generated target configurations and logs.
  Package tools reject unexpected archive directories and export destinations
  inside packaged source directories. A failed checksum replacement restores
  the previous export.
- Made AT21CS01 Standard Speed exclusive to one address claim on a physical
  wire, including across same-address rebinds and Bus resets. Mixed-speed
  multi-drop requests fail before device traffic.
- Kept each Standard-Speed protocol segment uninterrupted so an inter-byte
  idle gap cannot abort or reinterpret a read or command, or commit a partial
  page write.
- Added a 24 ms Standard-Speed transfer deadline while retaining the 9 ms
  High-Speed and presence deadlines.
- Corrected the chip reference's `t_RD` and `t_MRS` rise-time relations and
  documented the ESP32 Backend's pull-up and rise-time limits.
- Corrected detection of document links that escape the package.

## [2.0.0] - 2026-08-05

### Changed

- Replaced the v1 monolithic/pin-owned API with externally owned synchronous
  Backend, Bus and Driver objects.
- Made one Bus own one wire's address claims, Reset generation, diagnostics and
  fixed 10 ms released-high post-write hold.
- Added exact NACK-phase, transport-fault and conservative mutation evidence.
- Made AT21CS11 High-Speed-only admission explicit.
- Added explicit hot-plug recovery with an optional polarity-selectable detect
  input or firmware-owned bounded polling.
- Made multi-frame EEPROM and Security reads whole-call transactional: a later
  frame failure leaves the caller buffer unchanged.
- Added explicit permanent Security Lock, ROM-zone and ROM Freeze provisioning
  guidance to public/Doxygen documentation and installed API comments.
- Reduced the examples to one bounded single-device CLI and one concise
  two-wire/two-device CLI.
- Curated package contents and added clean package consumers for the core and
  both examples on ESP32-S2/S3.
- Made version generation deterministic and added documentation, packaging and
  CI checks.

### Removed

- Removed v1 compatibility APIs, current-address reads, hidden recovery/retry,
  product-specific example data models and the superseded alternative
  framework path.
- Removed obsolete migration plans, duplicate stale reference extracts,
  completed implementation prompts, superseded stage records, raw HIL
  transcripts and the consumed one-shot destructive fixture; retained a concise
  hardware-validation record.

**Qualification**

- Passed an authorized 85-check destructive functional HIL run on one
  ESP32-S2/AT21CS11 setup. Waveform/electrical and other physical topologies
  remain unqualified and are not claimed.

**Earlier releases**

The published 1.x history is available in the release notes for
[v1.1.0](https://github.com/janhavelka/AT21CS11/releases/tag/v1.1.0),
[v1.1.1](https://github.com/janhavelka/AT21CS11/releases/tag/v1.1.1),
[v1.1.2](https://github.com/janhavelka/AT21CS11/releases/tag/v1.1.2),
[v1.2.0](https://github.com/janhavelka/AT21CS11/releases/tag/v1.2.0),
[v1.2.1](https://github.com/janhavelka/AT21CS11/releases/tag/v1.2.1), and
[v1.3.0](https://github.com/janhavelka/AT21CS11/releases/tag/v1.3.0).
Version 2 is intentionally API-breaking and provides no v1 compatibility
wrapper; see [migration notes](docs/MIGRATION.md).
