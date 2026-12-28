# AT21CS11 functional bug audit

2026-12-25 · [`main` at `e0ee6445daa8`](https://github.com/janhavelka/AT21CS11/commit/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24)

**Review on 2026-12-28 at `2cdf531`** · Both findings remain open at low severity. Both affect example CLI output. Neither establishes a Driver or Bus defect. The implementation and tests are unchanged since the audited commit.

## Scope and evidence

Driver and Bus lifecycle, generation and claims, write holds and partial effects, read ranges, speed transitions, permanent state commands, ESP32 transfer timing and cleanup, shared CLI and automatic hot-plug policy. Reviewed contracts, workflow definitions and targeted test cases.

The original audit compared operation paths to public contracts, the local chip reference and native tests. For this review, a temporary C++17 harness exercised the actual Driver, Bus, ESP32 test backend and example command handlers with scripted SI/O levels. It used the shared example 01 engine and the example 02 loop with stubbed Arduino serial I/O and time. The results below are host observations. No hardware or SDK build was run.

[`src/AT21CS.cpp:60-257`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L60-L257) · [`src/AT21CS.cpp:336-854`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L336-L854) · [`src/AT21CS.cpp:937-1082`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L937-L1082) · [`src/AT21CS.cpp:1084-1481`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L1084-L1481) · [`src/Bus.cpp:223-591`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/Bus.cpp#L223-L591) · [`src/platform/esp32/Esp32Transport.cpp:295-677`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/platform/esp32/Esp32Transport.cpp#L295-L677) · [`examples/common/WireInstance.h:181-256`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/WireInstance.h#L181-L256) · [`examples/common/BringupCli.h:142-160`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/BringupCli.h#L142-L160) · [`test/test_lifecycle.cpp:870-1002`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/test/test_lifecycle.cpp#L870-L1002) · [`test/test_bringup_cli.cpp:113-159`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/test/test_bringup_cli.cpp#L113-L159)

## 1. The manufacturer command can display a stale part or revision

**Retain with a narrower reproduction · Low severity.** Example 01 prints the word returned by `readManufacturerId()` alongside cached `detectedPart()` and `siliconRevision()` values. A direct read does not refresh these fields. A successful `probe()` does. The output is inconsistent only when the returned ID disagrees with the cache.

[`examples/common/BringupCli.h:147-159`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/BringupCli.h#L147-L159) · [`src/AT21CS.cpp:792-809`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L792-L809) · [`src/AT21CS.cpp:246-252`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L246-L252) · [`test/test_bringup_cli.cpp:113-130`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/test/test_bringup_cli.cpp#L113-L130)

**Host reproduction** · Initialize with `0x00D380` and script each response independently for the next `manufacturer` command.

| Returned ID | Observed CLI labels | Labels decoded from the response |
| --- | --- | --- |
| `0x00D380` | `part=AT21CS11 revision=0` | AT21CS11, revision 0 (control) |
| `0x00D200` | `part=AT21CS11 revision=0` | AT21CS01, revision 0 |
| `0x00D385` | `part=AT21CS11 revision=0` | AT21CS11, revision 5 (synthetic) |

**Evidence limit** · The [Microchip datasheet](AT21CS01-AT21CS11-1-Kbit-Serial-EEPROM-Data-Sheet-DS20005857.pdf) (DS20005857I, May 2026, §8.5, Table 8-2) assigns bits D2–D0 to revision and lists revision 0 for both parts. Section 4.1.1 requires Discovery before commands after power-up. The scripted replies establish the formatting error. They do not establish that a freshly plugged device will answer a direct read before recovery or that revision 5 hardware exists.

**Recommended fix and regression test** · Decode both labels from the returned word using the [command table masks](../include/AT21CS/CommandTable.h#L33-L37). Assert the rightmost column for each input while leaving the Driver's cached identity unchanged.

## 2. Manual probe can leave the CLI serial-number status stale

**Retain · Low severity.** Both examples can report `current=yes` after a failed manual `probe`. The Driver reports the failure and updates its state correctly. The misleading field is the example's freshness flag. The `status` command does not print the serial bytes.

[`examples/common/BringupCli.h:142-145`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/BringupCli.h#L142-L145) · [`examples/02_multi_device_cli/main.cpp:91-98`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/02_multi_device_cli/main.cpp#L91-L98) · [`examples/common/WireInstance.h:181-193`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/WireInstance.h#L181-L193) · [`examples/common/WireInstance.h:467-470`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/WireInstance.h#L467-L470) · [`examples/common/StatusText.h:109-112`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/StatusText.h#L109-L112) · [`src/AT21CS.cpp:984-1004`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L984-L1004)

**Host reproduction** · With detection disabled, let startup read a valid serial and complete a successful automatic probe. Before the next poll, simulate a manufacturer read-address NACK on `probe`, then run `status`. Repeat with `probe B` and `status B` in example 02. Both report `NACK_DEVICE_ADDRESS` followed by `state=OFFLINE` and `identity-known=yes current=yes`.

**Control and duration** · Both manual handlers call `driver.probe()` directly. An automatic probe with the same NACK calls `noteProbe()` and immediately yields `identity-known=yes current=no`. In the manual NACK case, the next [scheduled recovery](../examples/common/WireInstance.h#L118-L127) cleared the flag [even though recovery failed](../examples/common/WireInstance.h#L195-L205).

The next poll is not a general time bound. In a separate example 01 run, after a valid startup serial read, a manual probe returned a different part ID (`0x00D200` instead of `0x00D380`). The Driver entered `FAULT` with `PART_MISMATCH`. The flag stayed set because [automatic service stops in FAULT](../examples/common/WireInstance.h#L91-L101).

**Recommended fix and regression test** · Share failure invalidation between manual and automatic probes. Keep automatic polling deadlines and `last-automatic` reporting independent of manual commands. For both examples, assert `identity-known=yes current=no` immediately after either failure, retain the previous serial bytes for comparison and leave the other wire unchanged.
