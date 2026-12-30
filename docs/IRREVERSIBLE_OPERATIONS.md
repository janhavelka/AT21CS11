# Irreversible Security and ROM protection

The AT21CS01 and AT21CS11 contain three one-way protection mechanisms. A
Reset, power cycle, firmware update, or later write cannot undo them.

> **Warning:** Keep these APIs out of normal application command paths. Use
> them only in a deliberate provisioning procedure for an identified device.
> The two shipped examples intentionally do not expose them.

## What each operation changes

| API | Permanent effect | What it does not do |
|---|---|---|
| `Driver::permanentlyLockSecurity()` | Prevents all future writes to Security-user bytes `0x10..0x1F`; the entire 32-byte Security register is then read-only. | It does not protect the main EEPROM. |
| `Driver::permanentlyEnableRomZone(zone)` | Makes one 32-byte main-EEPROM zone read-only forever. | It does not affect other zones or the Security register. |
| `Driver::permanentlyFreezeRomZones()` | Locks the current four ROM-zone configuration bits forever. | It does not freeze EEPROM data and does not make a writable zone read-only. |

The ROM-zone index passed to the API maps directly to the main EEPROM:

| Zone | EEPROM bytes | ROM-zone register |
|---:|---|---:|
| 0 | `0x00..0x1F` | `0x01` |
| 1 | `0x20..0x3F` | `0x02` |
| 2 | `0x40..0x5F` | `0x04` |
| 3 | `0x60..0x7F` | `0x08` |

Freeze is the easiest operation to misunderstand. After Freeze:

- zones already enabled as ROM remain permanently read-only;
- zones not enabled remain writable;
- those writable zones can never later be converted to ROM.

Therefore, configure and verify every desired ROM zone before Freeze. Do not
call `permanentlyFreezeRomZones()` merely to inspect an unknown device: when
the precheck finds an unfrozen device, the same call performs the permanent
Freeze operation. The datasheet provides no separate read-only Freeze query,
and the library does not invent one.

## Safe provisioning order

Use an explicit, operator-authorized sequence. Each permanent call below
writes its evidence to a `MutationResult result` supplied by the caller.
Check both the returned `Status` and that evidence before continuing.

1. Initialize the Driver, read the manufacturer ID and serial number, and
   compare them with the device authorized for provisioning.
2. Write all EEPROM and Security-user data, then read back and compare every
   byte.
3. If required, call `permanentlyLockSecurity(result)` and verify its result.
4. For every EEPROM zone that must become read-only, call
   `permanentlyEnableRomZone(zone, result)`. Check the result, then confirm
   that `readRomZoneState(zone, enabled)` succeeds and sets `enabled` to true.
5. Read all four zone states and compare the complete map with the approved
   map.
6. Only if the map is final and explicitly approved, call
   `permanentlyFreezeRomZones(result)` and verify its result.
7. Perform final readback and record the serial number, Security Lock state,
   four-zone map, returned `Status`, and `MutationResult`.

Never combine these steps with automatic discovery, retries, or a general
remote command endpoint. Never automatically replay an irreversible command.
If power or communication is lost, stop and inspect the device before deciding
whether another permanent command is authorized.

## Interpreting `MutationResult`

The returned `Status` and `MutationResult` must be considered together:

| Evidence | Meaning | Required caller action |
|---|---|---|
| `VERIFIED`, successful `Status` | The Driver observed the requested state and then confirmed the part type at this address. | Record the result and continue. |
| `VERIFIED` with `alreadyApplied == true` | The precheck found the state already permanent; this call did not program it again. | Confirm that the observed state is expected for this device. |
| `ACCEPTED`, failed `Status` | The device accepted the command, but post-write verification failed. | Assume it may be permanent; do not replay automatically. |
| `MAY_HAVE_COMMITTED` | Transport evidence cannot prove whether the permanent command committed. | Quarantine the device for deliberate inspection; do not replay automatically. |
| `NOT_ATTEMPTED` | No accepted mutation payload was established. | Still obey the returned `Status`; `INDETERMINATE` is not permission to retry. |

A provisioning step is confirmed only when `status.ok()` is true and
`result.effect == MutationEffect::VERIFIED`. Any other combination requires a
human or product-specific recovery decision outside this library.

## What the library sends

Each permanent call checks the state first. It writes only if the check
succeeds and the requested protection is absent. After an accepted write
and the write hold, it checks the state again.

- **Security Lock** uses `2h/W` and memory address `0x60`. An ACK at that
  address means unlocked. A NACK can mean locked. If Stop fails after that
  NACK, the Driver returns `INDETERMINATE` with phase `STOP` immediately.
  The Driver adds data byte `0x00` for the Lock write
  (DS20005857I §§7.5 and 7.5.2, pp. 24–25).
- **ROM-zone enable** reads the selected register with opcode `7h`.
  `0x00` means writable. `0xFF` can mean protected. Other values return
  `VERIFY_MISMATCH`. The write sets the register to `0xFF`
  (§§9.2.1–9.2.2, pp. 32–33, Table 9-3).
- **ROM Freeze** checks the `1h/W` device address. An ACK means unfrozen.
  A NACK can mean frozen. The Freeze write uses address `0x55` and data
  `0xAA` (§9.2.3, p. 34).

### Absence during a check

The pull-up holds an undriven line high. An absent chip can therefore look
like a NACK or a byte of `0xFF` (DS20005857I §4.1.3.4, pp. 16–17).
For all three operations the Driver follows a protected answer with a
direct three-byte manufacturer ID read at the same address and speed
(§8.5, p. 30, Table 8-2). This also applies to `readSecurityLockState()`
and `readRomZoneState()`.

A match shows that a chip of the detected part type answered at this
address after the protected answer. Another chip of the same type could
answer. Compare the serial number before and after provisioning. The ID
read cannot prove continuous contact during the answer itself. A brief
interruption that ends before the ID read can still look like protection.
Repeat the read-only state checks in steps 4, 5 and 7.

If the ID read fails, the Driver returns `INDETERMINATE` with the read's
error detail. A different or unknown part gives `INDETERMINATE` with the
raw ID. A failed state read leaves the output false. The state is unknown.
Stop provisioning on any failed check. An `INDETERMINATE` precheck means
the Driver sent no permanent write (`NOT_ATTEMPTED`). After an accepted
write, an `INDETERMINATE` postcheck leaves `ACCEPTED`. Do not repeat the write.

### Timing

A protected answer costs one extra frame, at most once per public call.
Other answers cost no extra frame. These estimates use the ESP32 Backend's
bit timing. No hardware measurements were made. The transfer deadline
bounds the extra frame.

| Speed | Time for the extra ID frame | Transfer deadline |
|---|---|---|
| High Speed | About 0.9 ms (`160 + 36 × 16 + 160` µs) | 9 ms |
| Standard Speed (AT21CS01 only) | About 3.6 ms (`650 + 36 × 64 + 650` µs) | 24 ms |

After a write in which a payload byte was or may have been accepted, the Bus
keeps SI/O released high for 10 ms. It does not ACK-poll or replay a mutation.
The application should call the public Driver methods rather than constructing
raw command frames.
