# AT21CS11 functional bug audit

2026-12-25 · [`main` at `e0ee6445daa8`](https://github.com/janhavelka/AT21CS11/commit/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24)

**Resolution on 2026-12-28** · Both low-severity findings are fixed in the examples. The Driver, Bus and Backend are unchanged. The observations below describe the original code reviewed at `2cdf531`. The three new command tests reproduced the failures on `00d2ec0` before the fixes.

## Scope and evidence

Driver and Bus lifecycle, generation and claims, write holds and partial effects, read ranges, speed transitions, permanent state commands, ESP32 transfer timing and cleanup, shared CLI and automatic hot-plug policy. Reviewed contracts, workflow definitions and targeted test cases.

The original audit compared operation paths to public contracts, the local chip reference and native tests. For this review, a temporary C++17 harness exercised the actual Driver, Bus, ESP32 test backend and example command handlers with scripted SI/O levels. It used the shared example 01 engine and the example 02 loop with stubbed Arduino serial I/O and time. The results below are host observations. No hardware or SDK build was run.

[`src/AT21CS.cpp:60-257`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L60-L257) · [`src/AT21CS.cpp:336-854`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L336-L854) · [`src/AT21CS.cpp:937-1082`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L937-L1082) · [`src/AT21CS.cpp:1084-1481`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L1084-L1481) · [`src/Bus.cpp:223-591`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/Bus.cpp#L223-L591) · [`src/platform/esp32/Esp32Transport.cpp:295-677`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/platform/esp32/Esp32Transport.cpp#L295-L677) · [`examples/common/WireInstance.h:181-256`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/WireInstance.h#L181-L256) · [`examples/common/BringupCli.h:142-160`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/BringupCli.h#L142-L160) · [`test/test_lifecycle.cpp:870-1002`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/test/test_lifecycle.cpp#L870-L1002) · [`test/test_bringup_cli.cpp:113-159`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/test/test_bringup_cli.cpp#L113-L159)

## 1. The manufacturer command can display a stale part or revision

**Fixed · Low severity.** Example 01 printed the word returned by `readManufacturerId()` alongside cached `detectedPart()` and `siliconRevision()` values. A direct read does not refresh these fields. A successful `probe()` does. The output was inconsistent only when the returned ID disagreed with the cache.

[`examples/common/BringupCli.h:147-159`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/BringupCli.h#L147-L159) · [`src/AT21CS.cpp:792-809`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L792-L809) · [`src/AT21CS.cpp:246-252`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L246-L252) · [`test/test_bringup_cli.cpp:113-130`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/test/test_bringup_cli.cpp#L113-L130)

**Host reproduction** · Initialize with `0x00D380` and script each response independently for the next `manufacturer` command.

| Returned ID | Observed CLI labels | Labels decoded from the response |
| --- | --- | --- |
| `0x00D380` | `part=AT21CS11 revision=0` | AT21CS11, revision 0 (control) |
| `0x00D200` | `part=AT21CS11 revision=0` | AT21CS01, revision 0 |
| `0x00D385` | `part=AT21CS11 revision=0` | AT21CS11, revision 5 (synthetic) |

**Evidence limit** · The [Microchip datasheet](AT21CS01-AT21CS11-1-Kbit-Serial-EEPROM-Data-Sheet-DS20005857.pdf) (DS20005857I, May 2026, §8.5, Table 8-2) assigns bits D2–D0 to revision and lists revision 0 for both parts. Section 4.1.1 requires Discovery before commands after power-up. The scripted replies establish the formatting error. They do not establish that a freshly plugged device will answer a direct read before recovery or that revision 5 hardware exists.

**Verification** · The command now derives both labels from one response using the [command table masks](../include/AT21CS/CommandTable.h#L33-L37). In [test_bringup_cli.cpp](../test/test_bringup_cli.cpp), `test_bringup_manufacturer_reports_returned_id_without_changing_cache` verifies the rightmost column, a synthetic acknowledged `0xFFFFFF` (`UNKNOWN`, revision 7), and an address NACK with no ID line. It checks the exact output, one transfer and unchanged cached identity in every case.

## 2. Manual probe can leave the CLI serial-number status stale

**Fixed · Low severity.** Both examples could report `current=yes` after a failed manual `probe`. The Driver reports the failure and updates its state correctly. The misleading field was the example's freshness flag. The `status` command does not print the serial bytes.

[`examples/common/BringupCli.h:142-145`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/BringupCli.h#L142-L145) · [`examples/02_multi_device_cli/main.cpp:91-98`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/02_multi_device_cli/main.cpp#L91-L98) · [`examples/common/WireInstance.h:181-193`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/WireInstance.h#L181-L193) · [`examples/common/WireInstance.h:467-470`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/WireInstance.h#L467-L470) · [`examples/common/StatusText.h:109-112`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/StatusText.h#L109-L112) · [`src/AT21CS.cpp:984-1004`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L984-L1004)

**Host reproduction** · With detection disabled, let startup read a valid serial and complete a successful automatic probe. Before the next poll, simulate a manufacturer read-address NACK on `probe`, then run `status`. Repeat with `probe B` and `status B` in example 02. Both report `NACK_DEVICE_ADDRESS` followed by `state=OFFLINE` and `identity-known=yes current=yes`.

**Control and duration** · Both manual handlers called `driver.probe()` directly. An automatic probe with the same NACK called `noteProbe()` and immediately yielded `identity-known=yes current=no`. In the manual NACK case, the next [scheduled recovery](../examples/common/WireInstance.h#L118-L127) cleared the flag [even though recovery failed](../examples/common/WireInstance.h#L201-L211).

The next poll is not a general time bound. In a separate example 01 run, after a valid startup serial read, a manual probe returned a different part ID (`0x00D200` instead of `0x00D380`). The Driver entered `FAULT` with `PART_MISMATCH`. The flag stayed set because [automatic service stops in FAULT](../examples/common/WireInstance.h#L91-L101).

**Verification** · Both handlers now use `WireInstance::probe()`. A failed probe clears freshness immediately while preserving the previous serial for comparison. Manual probes leave automatic history and deadlines intact.

- [Command tests](../test/test_bringup_cli.cpp) `test_bringup_manual_probe_nack_invalidates_serial` and `test_bringup_manual_probe_part_mismatch_invalidates_serial` check example 01 dispatch and immediate status after each failure.
- [Policy tests](../test/test_example_policy.cpp) `test_manual_probe_failure_isolated_to_selected_wire_and_preserves_cadence`, `test_manual_probe_preserves_serial_evidence_until_next_serial_read` and `test_automatic_probe_failure_still_updates_history_and_cadence` cover wire isolation, formatted status, retained serial comparison and recovery timing. A manual NACK at 200 ms leaves recovery due at 1100 ms after a successful automatic probe at 100 ms. A part mismatch stops automatic work.
- A temporary host replay drove `probe B` and `status B` through the example 02 loop with stubbed Arduino serial I/O and time. Both failures changed from `current=yes` to `current=no` after the fix. Wire A stayed ready and untouched. The registered tests exercise the two-wire helper and formatter. The shell replay was separate. No physical hot-plug test was performed.
