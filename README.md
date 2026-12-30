# AT21CS01 / AT21CS11 synchronous driver

`AT21CS01_AT21CS11` is a fixed-state C++ driver for the Microchip AT21CS01 and
AT21CS11 1-Kbit single-wire EEPROMs. The core API is framework-neutral.
ESP32-S2 and ESP32-S3 share one Backend with two build options.

| Framework | Build-tested configuration | Getting started |
|---|---|---|
| Arduino-ESP32 | Arduino 3.3.11, PioArduino `platform-espressif32` 55.03.311 | [Minimal Arduino setup](#minimal-arduino-setup), [example environments](#examples-and-configuration) |
| Native ESP-IDF | `idf.py` 6.0.1 | [Component integration](docs/ESP_IDF.md), [single-device CLI](examples/esp_idf/basic/README.md) |

The published [v2.0.0 release](https://github.com/janhavelka/AT21CS11/releases/tag/v2.0.0)
predates native ESP-IDF support, the Standard-Speed fixes, the CLI identity
corrections and the Security Lock and ROM-zone verification fixes.
The checkout still reports `2.0.0`. Use the source commit to
identify unreleased builds. See the [changelog](CHANGELOG.md#unreleased)
and [migration notes](docs/MIGRATION.md).

`library.json` lists `espidf` because the package ships the ESP-IDF component and native example; PlatformIO `framework = espidf` builds are not tested (only `idf.py` 6.0.1 for esp32s3/esp32s2).

The recorded hardware run passed 85 checks on one ESP32-S2 and AT21CS11
using Arduino. Native ESP-IDF evidence covers compilation, linking and IRAM
placement. Waveform and electrical qualification remain open. See the
[hardware validation record](docs/HARDWARE_VALIDATION.md) for the board and
device tested.

## Operating model

Device operations validate their inputs, perform bounded work synchronously
and return a `Status` plus any documented result evidence. Once a call starts,
firmware cannot asynchronously cancel it.

The library creates no task, queue, scheduler, application-facing mutex, retry
loop, hot-plug poller, logger or persistence service. The ESP32 Backend uses
private bounded timing-critical facilities only to preserve physical bit
timing. Firmware owns serialization, scheduling, retries, backoff, identity
association, logging, persistence and safety policy.

A page write uses one bounded frame. If the device accepted or may have
accepted a payload byte, the Bus holds SI/O released high for 10 ms without
ACK polling. A failed hold blocks further frames until it completes. For
predictable scheduling, use `Driver::writeEepromPage()` and schedule other
work between pages.

In AT21CS01 Standard Speed, the ESP32 Backend keeps each uninterrupted
protocol segment interrupt-masked. This prevents an inter-byte idle gap from
aborting or reinterpreting a read or command, or from committing a partial
page write. A repeated Start begins a new segment after its required released-
high interval. The longest segment, a maximum 8-byte page-write frame, masks
interrupts for about 5.8 ms. High-Speed operation has substantially lower
interrupt latency.

### ESP32 pull-up and rise-time envelope

The ESP32 Backend uses fixed read sample points. After it releases SI/O, the
board must raise the line within 0.60 microseconds in High Speed or 1.00
microsecond in Standard Speed:

| Mode | Host read-low time | Sample point from falling edge | Rise-time budget |
|---|---:|---:|---:|
| High Speed | 1.2 microseconds | 1.8 microseconds | 0.60 microseconds |
| Standard Speed | 6.0 microseconds | 7.0 microseconds | 1.00 microsecond |

At a 3.3 V pull-up supply, a useful first-order estimate from 0.5 V to the
0.7-V_PUP input threshold is `tPUP ~= 1.04 * R_PUP * C_BUS`. The High-Speed
budget therefore gives these approximate maximum pull-up resistances:

| Total `C_BUS` | Approximate maximum `R_PUP` for High Speed |
|---:|---:|
| 100 pF | 5.8 kOhm |
| 330 pF | 1.7 kOhm |
| 1000 pF | 0.58 kOhm |

These estimates cover rise time alone. Choose an external resistor that also
meets the [datasheet](#protocol-reference) DC limits for your part and supply
voltage and the GPIO's sink-current limit. Include connector, cable, device
and probe capacitance. Verify the released-high waveform on the actual board.

## Object ownership

One physical SI/O wire has exactly one Backend and one Bus. One to eight
Drivers with unique three-bit addresses may share that Bus:

```text
SI/O pin -> Esp32Transport -> Bus -> Driver address 0
                                -> Driver address 1
```

A shared Bus is High-Speed only. AT21CS01 Standard Speed requires exactly one
physically attached AT21CS01 and its sole Driver claim on the Bus. The Bus
enforces exclusivity among claimed Drivers, but software cannot detect an
attached chip for which firmware created no Driver.

Two physical pins use two independent tuples and may both use address zero:

```text
pin A -> Backend A -> Bus A -> Driver A (address 0)
pin B -> Backend B -> Bus B -> Driver B (address 0)
```

Reset generation, address claims and the 10 ms write hold are shared only by
Drivers on the same Bus. State never leaks between independent Buses. A tuple
may be called a *wire instance* in application documentation; there is no
public channel abstraction.

Objects are externally owned, non-copyable and non-movable. Start them in this
order and shut them down in reverse order:

1. `Esp32Transport::begin()`
2. `Bus::bind()`
3. `Driver::begin()` or `Driver::bind()` followed by `Driver::initialize()`
4. `Driver::end()`
5. successful `Bus::end()`
6. `Esp32Transport::end()`

Keep the Backend alive if `Bus::end()` fails, then retry the Bus shutdown
explicitly.

## Public API at a glance

- Backend lifecycle: `Esp32Transport::begin()`, `Esp32Transport::end()`,
  `Esp32Transport::isInitialized()` and `Esp32Transport::descriptor()`.
- Bus lifecycle/diagnostics: `Bus::bind()`, `Bus::end()`,
  `Bus::hasPresenceIndicator()`, `Bus::readPresenceIndicator()`,
  `Bus::generation()` and `Bus::snapshot()`.
- Driver lifecycle: `Driver::bind()`, `Driver::initialize()`,
  `Driver::begin()`, `Driver::recover()`, `Driver::end()` and
  `Driver::probe()`.
- EEPROM: `Driver::readEeprom()`, `Driver::writeEepromPage()` and
  `Driver::writeEeprom()`.
- Security: `Driver::readSecurity()`, `Driver::writeSecurityUserPage()`,
  `Driver::writeSecurityUser()`, `Driver::readSecurityLockState()` and
  `Driver::permanentlyLockSecurity()`.
- Identity and speed: `Driver::readSerialNumber()`,
  `Driver::readManufacturerId()` and `Driver::setSpeedMode()`.
- ROM protection: `Driver::readRomZoneState()`,
  `Driver::permanentlyEnableRomZone()` and
  `Driver::permanentlyFreezeRomZones()`.
- Cached inspection: `Driver::isBound()`, `Driver::isInitialized()`,
  `Driver::isOnline()`, `Driver::state()`, `Driver::lastStatus()`,
  `Driver::lastError()` and `Driver::snapshot()`.

See the installed headers under `include/AT21CS/` for exact signatures and
value types.

## Minimal Arduino setup

```cpp
#include <Arduino.h>
#include "AT21CS/AT21CS.h"
#include "AT21CS/platform/esp32/Esp32Transport.h"

AT21CS::Esp32Transport backend;
AT21CS::Bus bus;
AT21CS::Driver device;

void setup() {
  Serial.begin(115200);
  AT21CS::Esp32TransportConfig backendConfig{};
  backendConfig.sioPin = 6;
  backendConfig.presencePin = -1;

  AT21CS::Status status = backend.begin(backendConfig);
  if (!status.ok()) {
    Serial.println(status.msg);
    return;
  }

  AT21CS::BusConfig busConfig{};
  busConfig.transport = backend.descriptor();
  status = bus.bind(busConfig);
  if (!status.ok()) {
    Serial.println(status.msg);
    backend.end();
    return;
  }

  AT21CS::Config deviceConfig{};
  deviceConfig.addressBits = 0;
  deviceConfig.expectedPart = AT21CS::PartType::AT21CS11;
  status = device.begin(bus, deviceConfig);
  if (!status.ok()) {
    Serial.println(status.msg);
    // Keep valid bindings for a later recovery attempt after attachment.
    return;
  }
  Serial.println(AT21CS::toString(device.detectedPart()));
}

void loop() {
  // Call synchronous operations here. Firmware decides the cadence.
}
```

Choose an SI/O pin suitable for your board, connect a common ground and fit
an external pull-up. GPIO 6 is an example. Check the
[rise-time budget](#esp32-pull-up-and-rise-time-envelope) for your wiring.

## Hot-plug behavior

An absent device leaves valid Backend, Bus and Driver bindings intact.
For a bound Driver with detection disabled, check the returned `Status`
and state before choosing the next operation.

| Driver condition | Next step |
|---|---|
| Initialized in `READY` or `DEGRADED` | Use `Driver::probe()` for a liveness check. |
| `OFFLINE`, `UNINIT`, or `DEGRADED` with `isInitialized() == false` | Use `Driver::recover()` for one Reset/Discovery attempt. |
| `FAULT` after a part mismatch during initialization, recovery or a probe | Automatic service stops. Check the device and configuration, then rebind and initialize with `Driver::begin()`. Both `probe()` and `recover()` reject this state. |

### Optional detect input

`Esp32TransportConfig::presencePin == -1` disables detection. An enabled valid
GPIO must differ from SI/O. `presenceActiveHigh` selects whether high or low
means logically present. The Backend configures this as a plain input with no
internal pull; board hardware must provide a stable external bias.

`Bus::readPresenceIndicator()` takes one bounded raw logical Bus-wide sample.
When disabled it returns `UNSUPPORTED_COMMAND`; logical false means absent;
callback faults remain errors rather than being converted to absence. The
sample is a connector/Bus hint, not proof of a chip or address.

Firmware should debounce the input and call `Driver::recover()` once after a
stable attachment. The examples sample every 20 ms and require 100 ms of
stability. A recovery Reset affects every Driver sharing the Bus, and a single
detect input cannot distinguish their addresses.

### No detect input

For a fixed, non-hot-plugged device, leave `presencePin == -1` and no polling is
required. Do not call `Bus::readPresenceIndicator()` when detection is
disabled; it returns `UNSUPPORTED_COMMAND`.

For removable devices, firmware can schedule one probe or recovery attempt
per polling interval. The examples use 1,000 ms between automatic attempts.
After power-up the device needs Reset/Discovery before a probe. Transport failures
may leave a Driver `DEGRADED` until its configured `offlineThreshold` is
reached.

Without a detect signal, idle removal is unknowable until an explicit operation
or scheduled probe fails. Removal and replacement entirely between polls may be
missed. A replacement that returns before the Driver reaches `OFFLINE` may also
be unobservable. After successful recovery, firmware may read and compare the
serial number before using application-owned data associated with the previous
device.

The library never wakes itself, debounces, retries, tracks attachment
generations or decides replacement policy.

## RTOS integration

Use one firmware task or cooperative loop to own all AT21CS objects and call
them sequentially. On ESP32, pin the owner task to one core because the Backend
uses per-core cycle counts. Call from task context only. Drivers sharing one
Bus must always have the same owner.

Other application tasks may exchange copied application-defined messages with
that owner. Queue capacity, priorities, deadlines, backoff and result routing
remain firmware policy. The library ships no RTOS wrapper or owner framework.

Simultaneous calls from multiple tasks, even to separate ESP32 Backend
instances, are outside the current qualification. Separate tasks should be used
only after that exact Backend and hardware arrangement has been independently
qualified for concurrent timing.

## Errors, reads and writes

Validation and state errors are distinct from a device NACK and from transport
timeout, stalled clock, stuck line or I/O failure. `Status.detail` preserves the
protocol phase and byte index where applicable. Callers should branch on the
returned status instead of guessing from Driver state.

`readEeprom()` and `readSecurity()` use random reads with an explicit memory
address. They collect each frame in fixed-size scratch storage and update the
caller buffer only after the whole request succeeds. The API has no
current-address read or I2C-style scan. `readManufacturerId()` reads the
three-byte ID directly and leaves the cached part, revision and ID unchanged.

`WriteResult` records a proven committed prefix, the last page's accepted-byte
evidence and whether that page may have committed. `MutationResult` similarly
distinguishes not attempted, possibly committed, accepted and verified
outcomes. Firmware must never automatically replay a possibly committed
mutation.

AT21CS11 supports High-Speed only; a Standard-Speed request fails before device
I/O.

Driver health counters record operations that provide device or lifecycle
evidence. Validation failures and bus-silent no-ops are intentionally
untracked; selecting an already-active speed therefore cannot clear a real
failure or move a `DEGRADED` Driver back to `READY`.

## Permanent Security and ROM protection

Security Lock, ROM-zone enable and ROM Freeze are irreversible provisioning
actions. The shipped examples deliberately do not expose them.

| Operation | Permanent result |
|---|---|
| `permanentlyLockSecurity()` | Locks Security-user bytes `0x10..0x1F`; it does not protect main EEPROM. |
| `permanentlyEnableRomZone(0..3)` | Makes one 32-byte EEPROM zone permanently read-only. Zones map in order to `0x00..0x1F`, `0x20..0x3F`, `0x40..0x5F`, and `0x60..0x7F`. |
| `permanentlyFreezeRomZones()` | Locks the current four-zone configuration. It does not freeze EEPROM data: disabled zones stay writable forever and can never later become ROM. |

The safe order is: verify the exact chip identity, write and read back all data,
Lock Security if required, enable and verify every desired ROM zone, reread the
complete four-zone map, and only then Freeze with explicit authorization. A
permanent step is confirmed only when `Status::ok()` is true and
`MutationResult::effect` is `VERIFIED`. Never automatically retry
`MAY_HAVE_COMMITTED` or accepted-but-unverified evidence; quarantine the device
for deliberate inspection.

All three operations check the manufacturer ID after a protected answer.
The Driver returns `INDETERMINATE` if it cannot confirm the detected part
type. It also returns `INDETERMINATE` if Stop fails after a Check Lock
memory-address NACK. A failed precheck prevents the write.
A failed postcheck preserves `ACCEPTED`. Stop provisioning and do not repeat
the write. A matching part type alone cannot establish chip identity or
continuous contact. Compare serial numbers and repeat the read-only checks.

See [the irreversible-operation guide](docs/IRREVERSIBLE_OPERATIONS.md) for the
zone map, exact method behavior, provisioning sequence and result handling.

The fixed 10 ms hold is the library's conservative software policy, not a claim
that every voltage, temperature, pull-up, board or waveform has been physically
qualified.

## Examples and configuration

| Program | Arduino build environment | Native ESP-IDF |
|---|---|---|
| [01. Single-device CLI](examples/01_basic_bringup_cli/main.cpp) | `ex_cli_s2`, `ex_cli_s3` | [Wiring, build and first session](examples/esp_idf/basic/README.md) |
| [02. Two-wire CLI](examples/02_multi_device_cli/main.cpp) | `ex_multi_s2`, `ex_multi_s3` | Arduino only |

Both shells for example 01 use the same [14-command engine](examples/common/BringupCli.h)
and hot-plug service. Example 02 services two independent wires from one owner.
Use `help` to list commands and `status` to inspect cached state. In example 02,
specify a wire, for example `probe B` followed by `status B`.

Example 01's `manufacturer` command prints the raw ID, part and revision from
one direct read. In both examples a failed `probe` clears serial freshness
immediately. `identity-known=yes current=no` means the previous serial is
available for comparison. A successful probe leaves freshness unchanged.
Only a successful serial read sets `current=yes`. The examples schedule this
read after successful startup or recovery.

From a Windows checkout, this command builds example 01 for ESP32-S3. Use
the environment from the table for another target or example.

```powershell
.\scripts\pio.cmd run -e ex_cli_s3
```

Both programs use the same [board settings](examples/common/BoardConfig.h).

| Setting | Primary | Secondary | Committed default |
|---|---|---|---|
| SI/O GPIO | `AT21CS_EXAMPLE_PRIMARY_SIO_PIN` | `AT21CS_EXAMPLE_SECONDARY_SIO_PIN` | `6`, `10` |
| detect GPIO | `AT21CS_EXAMPLE_PRIMARY_PRESENCE_PIN` | `AT21CS_EXAMPLE_SECONDARY_PRESENCE_PIN` | `-1`, `-1` |
| detect active-high | `AT21CS_EXAMPLE_PRIMARY_PRESENCE_ACTIVE_HIGH` | `AT21CS_EXAMPLE_SECONDARY_PRESENCE_ACTIVE_HIGH` | `1`, `1` |
| address bits | `AT21CS_EXAMPLE_PRIMARY_ADDRESS_BITS` | `AT21CS_EXAMPLE_SECONDARY_ADDRESS_BITS` | `0`, `0` |
| expected part (`1` or `11`) | `AT21CS_EXAMPLE_PRIMARY_PART` | `AT21CS_EXAMPLE_SECONDARY_PART` | `11`, `11` |

Override these with PlatformIO `build_flags` or native
`target_compile_definitions` on the example's main component. The shared
header checks both sets of pins even in example 01. If you assign GPIO 10
to the primary wire, move the secondary SI/O setting to a different pin.
Enabled detect pins require the external bias described above.

## Package and development checks

The package contains the public headers, sources, ESP-IDF component, both
example programs and consumer guides. CI checks the archive file list, the
manifest bytes and clean consumer builds. For native ESP-IDF, it builds the
CLI from the checkout and from the checksum-verified archive on both targets.
Separate smoke builds exercise the Backend with power management enabled and
disabled. The [contribution guide](https://github.com/janhavelka/AT21CS11/blob/main/CONTRIBUTING.md)
lists the host, static, build and package checks, including how to regenerate
`Version.h` from `library.json`.

## Protocol reference

The [AT21CS01/AT21CS11 datasheet](https://ww1.microchip.com/downloads/aemDocuments/documents/MPD/ProductDocuments/DataSheets/AT21CS01-AT21CS11-1-Kbit-Serial-EEPROM-Data-Sheet-DS20005857.pdf)
is Microchip DS20005857I. The verified PDF is `2247216` bytes with SHA-256
`704577264C3B6C60B2D14BE83A229F34C86433CC8951516641FB1DE9EC5DB1A5`.

## License

The library uses the [MIT license](LICENSE). See the [security policy](https://github.com/janhavelka/AT21CS11/blob/main/SECURITY.md) to report a vulnerability.
