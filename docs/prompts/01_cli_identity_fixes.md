# Fix both CLI identity findings in one pass

Implement, test, audit and deliver both findings in the [reviewed functional audit](../functional-audit-2026-12-25.md) on the current branch. Finish both in this run. The two fixes concern example output and the examples' serial tracking. Keep the Driver, Bus, Backend and public API unchanged.

## Prepare and delegate

1. Read [AGENTS.md](../../AGENTS.md), [CONTRIBUTING.md](../../CONTRIBUTING.md), the audit, [CI workflow](../../.github/workflows/ci.yml), `platformio.ini` and `tools/check_cli_contract.py`. Fetch, inspect branch, upstream and local changes, and fast-forward only when safe. Recheck both findings against the current tree. Preserve concurrent edits and any fixes already present.
2. **Spawn two subagents** in the shared checkout. Assign one the manufacturer and manual probe command tests in `test/test_bringup_cli.cpp`, the other the probe policy, cadence and two-wire tests in `test/test_example_policy.cpp`. Have them report test names, expected failures and any missing coverage. They own only their respective test files. No subagent may mutate Git, create branches or worktrees, or run competing builds.
3. As lead, own implementation edits, checker changes, shared test helpers, test registration and builds. Declare and register each new Unity test with `RUN_TEST` in `test/test_main.cpp`. Run the command tests against the original handlers first. Defer tests requiring a new helper until it exists. Confirm the observed failures match the audit, then implement both corrections. If a case already passes, determine why before changing code.

## 1. Decode the manufacturer response once

In `examples/common/BringupCli.h`, keep exactly one `readManufacturerId()` call in `handleManufacturer`. Preserve the existing status line. On failure print no ID line. On success derive every field of the ID line from the returned word.

- Use `AT21CS::cmd::MANUFACTURER_ID_PART_MASK` and compare against `MANUFACTURER_ID_AT21CS01_BASE` and `MANUFACTURER_ID_AT21CS11_BASE` from `include/AT21CS/CommandTable.h`. Map any other part code to `PartType::UNKNOWN`. Use `AT21CS::toString` and `MANUFACTURER_ID_REVISION_MASK` for the displayed labels.
- Keep the existing format, casts and line endings. Avoid cached accessors for this line. Do not probe, recover, refresh the cache, change part validation or add a command to example 02.
- Exercise the real command through `BringupCli` with the native test Backend. Initialize each case with `0x00D380`. Assert the exact output below, including the trailing LF, and verify cached manufacturer ID, detected part and silicon revision remain unchanged.

| Scripted reply | Expected ID line |
| --- | --- |
| `0x00D380` | `raw=0x00D380 part=AT21CS11 revision=0` |
| `0x00D200` | `raw=0x00D200 part=AT21CS01 revision=0` |
| `0x00D385` | `raw=0x00D385 part=AT21CS11 revision=5` |
| `0xFFFFFF` | `raw=0xFFFFFF part=UNKNOWN revision=7` |
| Read-address NACK | Error status only |

Supply an address ACK for all four successful reads, including the all-ones payload. The last two numeric IDs are synthetic inputs. Preserve the audit's distinction between host simulation and hardware behavior.

## 2. Invalidate serial freshness after a failed manual probe

In `examples/common/WireInstance.h`, add a small manual probe operation such as `AT21CS::Status WireInstance::probe()`. Call `driver.probe()` once and return the original status, detail and message. Share the failure rule with `HotPlugPolicy::noteProbe()`, for example through a common policy helper that only clears `_identityCurrent` on a failed status.

- Route `BringupCli::handleProbe` and `examples/02_multi_device_cli/main.cpp`'s `handleProbe` through that operation. Preserve wire validation, A/B selection and `printStatus` output. Keep example 01's Arduino and native ESP-IDF shells on the same engine.
- Preserve `identityKnown()` and all eight cached bytes. A successful probe preserves the existing freshness flag, including when false. Only a successful serial read may make it true. Leave automatic deadlines, last action/status, blocking, pending work, debounce and arbitration untouched by the manual policy update. The Driver's normal state transition still determines eligibility for recovery.
- Keep automatic probe accounting and terminal handling intact. Calling the entire automatic `noteProbe()` path manually would move the poll deadline and overwrite `last-automatic`. Avoid extra I/O, retries and changes to other commands.
- Update both `handleProbe` entries in `SINGLE_ACTION_MARKERS` and `MULTI_ACTION_MARKERS` in `tools/check_cli_contract.py`. Require the actual wire calls, e.g. `app._wire.probe()` and `wire->probe()`. Reject direct Driver bypasses in both handlers and retain the check for the real Driver call inside `WireInstance.h`. Verify each bypass fails the checker independently using temporary copies or in-memory substitutions.

## Regression evidence

Use the existing `Console`, `TestAccess::queueLineLevel`, policy tests and status formatter. Keep scripts within the Backend's bounded trace buffers. Use fresh fixtures, check queue results and `TestAccess::testOverflow()`, and seed policy observations separately when needed. Never increase production limits for a test.

1. With detection disabled, seed a known current serial and a successful automatic probe at 100 ms. Issue a manual probe at 200 ms. Test a read-address NACK (`NACK_DEVICE_ADDRESS`, `DEVICE_ADDRESS_READ`, `OFFLINE`) and a different part (`0x00D200` after `0x00D380`, `PART_MISMATCH`, `FAULT`) independently. Immediately check `identity-known=yes current=no`, retained bytes and unchanged automatic history, before any recovery. With the default 1000 ms poll interval, assert no recovery at 1099 ms and recovery due at 1100 ms after the NACK. In `FAULT` no automatic work is due.
2. Cover successful probes with current and stale serials, failure with no known serial, automatic failure, and a later successful serial comparison against retained bytes. Check that probing B leaves A unchanged. Exercise actual single-device dispatch and the two-wire helper plus formatter in registered tests. Also replay `probe B` and `status B` through the real example 02 handler for both failures, using a temporary host stub for Arduino serial I/O and time if needed. Distinguish temporary replay evidence from permanent test coverage.

## Verify and self-audit

Run the relevant checks from the repository root. On Windows use the existing wrapper exclusively. Follow AGENTS.md if it cannot locate PlatformIO.

```powershell
.\scripts\pio.cmd test -e native
.\scripts\pio.cmd test -e native_sanitize
python tools/check_cli_contract.py
python tools/check_idf_example_contract.py
python tools/test_check_idf_example_contract.py
python tools/check_docs.py
python tools/check_package.py --inspect
.\scripts\pio.cmd run -e ex_cli_s2 -e ex_cli_s3 -e ex_multi_s2 -e ex_multi_s3
git diff --check
```

Verify the shared engine builds for native ESP-IDF 6.0.1 on S2 and S3 using the example build commands in CONTRIBUTING.md or exact-commit CI. On Windows use `C:\esp\idf.cmd 6.0.1` and separate short build paths. Preserve dependency pins, both example layouts, command registrations, package allowlist, generated files, protected references and release version.

**Spawn a fresh read-only reviewer** to challenge the integrated diff and tests. Independently audit the diff yourself. Trace both handlers through success and failure, count wire operations, check state and timing side effects, and verify that tests actually ran and would detect the original defects. Resolve supported objections, record evidence for rejected ones and rerun affected checks. Update the audit's open status per finding with test names and verification limits. Preserve the original observations.

Follow AGENTS.md for staging, committing, pushing each meaningful completed chunk and verifying synchronization. Only the lead performs these steps. Follow its CI policy for the resulting change and verify any claimed CI result against the final SHA. Report each finding's disposition, regression evidence, checks passed, failed or blocked, reviewer and self-audit results, commit IDs and upstream status. Do not claim hardware validation from a host test or a build.
