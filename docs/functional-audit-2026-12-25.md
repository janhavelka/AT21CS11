# AT21CS11 functional bug audit

2026-12-25 · [`main` at `e0ee6445daa8`](https://github.com/janhavelka/AT21CS11/commit/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24)

**2 confirmed functional bugs.**

## Scope and evidence

Driver and Bus lifecycle, generation and claims, write holds and partial effects, read ranges, speed transitions, permanent state commands, ESP32 transfer timing and cleanup, shared CLI and automatic hot-plug policy. Reviewed contracts, workflow definitions and targeted test cases.

Static review compared operation paths to public contracts, the local chip reference and native test cases. The native C++17 probe linked the actual Driver, Bus and ESP32 test backend with the shared CLI. It initialized revision 0, read revision 5, and simulated a subsequent manufacturer address NACK. The probe reproduced both CLI findings with assertions and exited successfully. No hardware or SDK build was run.

[`src/AT21CS.cpp:60-257`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L60-L257) · [`src/AT21CS.cpp:336-854`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L336-L854) · [`src/AT21CS.cpp:937-1082`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L937-L1082) · [`src/AT21CS.cpp:1084-1481`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L1084-L1481) · [`src/Bus.cpp:223-591`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/Bus.cpp#L223-L591) · [`src/platform/esp32/Esp32Transport.cpp:295-677`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/platform/esp32/Esp32Transport.cpp#L295-L677) · [`examples/common/WireInstance.h:181-256`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/WireInstance.h#L181-L256) · [`examples/common/BringupCli.h:142-160`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/BringupCli.h#L142-L160) · [`test/test_lifecycle.cpp:870-1002`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/test/test_lifecycle.cpp#L870-L1002) · [`test/test_bringup_cli.cpp:113-159`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/test/test_bringup_cli.cpp#L113-L159)

## 1. Manufacturer command combines fresh ID with stale revision

**Low severity.** The example combines two observations. `readManufacturerId()` returns a fresh word, while the labels come from the last successful identification. This affects the displayed identity after a device change.

[`examples/common/BringupCli.h:147-159`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/BringupCli.h#L147-L159) · [`src/AT21CS.cpp:792-809`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L792-L809) · [`src/AT21CS.cpp:246-252`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L246-L252) · [`test/test_bringup_cli.cpp:113-130`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/test/test_bringup_cli.cpp#L113-L130)

**Reproduction** Initialize with manufacturer ID 0x00D380. Before the next scheduled probe, replace it with a responding device of revision 5 and run manufacturer, returning raw ID 0x00D385.

**Observed behavior** The CLI prints raw=0x00D385 part=AT21CS11 revision=0. The label and revision are copied from the cached initialization identity while the raw ID is obtained from the current transaction.

**Recommended fix** Derive the printed part and revision directly from the raw ID for this transaction using the command table masks. Keep any separately labeled cached identity distinct.

**Regression test** Initialize the native test backend with 0x00D380, script a direct manufacturer read returning 0x00D385 and assert the emitted revision is 5. Also return a different recognized part and verify the corresponding label.

## 2. Manual probe can leave the CLI serial-number status stale

**Low severity.** The example can label an old serial number as current between a failed manual probe and the next policy update. The driver still reports the failed probe and updates its health.

[`examples/common/BringupCli.h:142-145`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/BringupCli.h#L142-L145) · [`examples/02_multi_device_cli/main.cpp:91-98`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/02_multi_device_cli/main.cpp#L91-L98) · [`examples/common/WireInstance.h:181-193`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/WireInstance.h#L181-L193) · [`examples/common/WireInstance.h:467-470`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/WireInstance.h#L467-L470) · [`examples/common/StatusText.h:109-112`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/examples/common/StatusText.h#L109-L112) · [`src/AT21CS.cpp:984-1004`](https://github.com/janhavelka/AT21CS11/blob/e0ee6445daa8e5e635582f7e7bfba0f4125b6d24/src/AT21CS.cpp#L984-L1004)

**Reproduction** After a successful serial read and automatic probe, remove the device and issue the manual probe command before the next automatic poll. The manufacturer address NACK makes the Driver OFFLINE. Immediately request status.

**Observed behavior** Status simultaneously reports OFFLINE and identity-known=yes current=yes. With automatic probes, the same failure clears current identity through noteProbe. Both manual handlers call the Driver directly, leaving the hot-plug policy unaware of the failed liveness check.

**Recommended fix** Route manual and automatic probe outcomes through a shared WireInstance operation that invalidates current identity on failure. Preserve the existing manual and automatic cadence policy as appropriate.

**Regression test** Seed a valid serial observation, script a failed manual probe, then assert status reports identity-known=yes current=no and retains the previously observed serial. Exercise both CLI shells.
