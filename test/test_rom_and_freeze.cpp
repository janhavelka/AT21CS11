#include <cstddef>
#include <cstdint>
#include <initializer_list>

#include <unity.h>

#include "AT21CS/AT21CS.h"
#include "support/CliWireScript.h"
#include "support/TestBuilders.h"

using namespace AT21CS;
using namespace AT21CS::test;

namespace {

constexpr uint32_t CS01_ID = 0x00D202u;
constexpr uint32_t CS11_ID = 0x00D384u;
constexpr uint8_t EXPECTED_ROM_REGISTERS[4] = {0x01u, 0x02u, 0x04u, 0x08u};

TransferScript memoryAddressOnlyOk(const ExpectedTransfer& expectedTransfer) {
  TransferScript script{};
  script.expected = expectedTransfer;
  script.result.code = TransportCode::OK;
  script.result.phase = TransferPhase::STOP;
  script.result.firstDeviceAddressAcked = true;
  script.result.memoryAddressAcked = true;
  script.result.stopCompleted = true;
  return script;
}

TransferScript deviceAddressNack(const ExpectedTransfer& expectedTransfer) {
  TransferScript script{};
  script.expected = expectedTransfer;
  script.result.code = TransportCode::NACK;
  script.result.phase = TransferPhase::DEVICE_ADDRESS_WRITE;
  script.result.stopCompleted = true;
  return script;
}

TransferScript memoryAddressNack(const ExpectedTransfer& expectedTransfer) {
  TransferScript script{};
  script.expected = expectedTransfer;
  script.result.code = TransportCode::NACK;
  script.result.phase = TransferPhase::MEMORY_ADDRESS;
  script.result.firstDeviceAddressAcked = true;
  script.result.stopCompleted = true;
  return script;
}

TransferScript mutationWriteOk(const ExpectedTransfer& expectedTransfer) {
  TransferScript script{};
  script.expected = expectedTransfer;
  script.result.code = TransportCode::OK;
  script.result.phase = TransferPhase::STOP;
  script.result.dataBytesTransferred = 1;
  script.result.firstDeviceAddressAcked = true;
  script.result.memoryAddressAcked = true;
  script.result.stopCompleted = true;
  return script;
}

TransferScript mutationDataFailure(TransportCode code,
                                   int32_t detail,
                                   bool uncertain,
                                   const ExpectedTransfer& expectedTransfer) {
  TransferScript script{};
  script.expected = expectedTransfer;
  script.result.code = code;
  script.result.phase = TransferPhase::DATA_WRITE;
  script.result.detail = detail;
  script.result.currentWriteByteMayBeAccepted = uncertain;
  script.result.firstDeviceAddressAcked = true;
  script.result.memoryAddressAcked = true;
  return script;
}

TransferScript directReadFailure(TransportCode code,
                                 int32_t detail,
                                 const ExpectedTransfer& expectedTransfer) {
  TransferScript script{};
  script.expected = expectedTransfer;
  script.result.code = code;
  script.result.phase = TransferPhase::DEVICE_ADDRESS_READ;
  script.result.detail = detail;
  return script;
}

WaitScript mutationWaitOk() {
  WaitScript script{};
  script.result = auxiliaryOk(TransferPhase::WAIT_HIGH);
  script.advanceToDeadline = true;
  return script;
}

WaitScript mutationWaitFailure(TransportCode code, int32_t detail) {
  WaitScript script{};
  script.result.code = code;
  script.result.phase = TransferPhase::WAIT_HIGH;
  script.result.detail = detail;
  return script;
}

void queueMutationOk(ScriptedTransport& fake,
                     const ExpectedTransfer& expectedTransfer) {
  TEST_ASSERT_TRUE(
      fake.queueTransfer(mutationWriteOk(expectedTransfer)));
  TEST_ASSERT_TRUE(fake.queueWait(mutationWaitOk()));
}

ExpectedTransfer lockCheck(uint8_t addressBits = 0u) {
  ExpectedTransfer transfer = expected::addressOnly(
      expected::rawAddress(expected::LOCK_SECURITY_OPCODE,
                           addressBits, false),
      SpeedMode::HIGH_SPEED, expected::HIGH_SPEED_POST_HIGH_US);
  transfer.hasMemoryAddress = true;
  transfer.memoryAddress = 0x60u;
  return transfer;
}

ExpectedTransfer lockMutation(uint8_t addressBits = 0u) {
  const uint8_t value = 0u;
  return expected::pageWrite(
      expected::rawAddress(expected::LOCK_SECURITY_OPCODE,
                           addressBits, false),
      0x60u, &value, 1u, SpeedMode::HIGH_SPEED,
      expected::HIGH_SPEED_POST_HIGH_US);
}

ExpectedTransfer romRead(uint8_t zoneIndex) {
  return expected::randomRead(
      0x70u, EXPECTED_ROM_REGISTERS[zoneIndex], 0x71u, 1u,
      SpeedMode::HIGH_SPEED, expected::HIGH_SPEED_POST_HIGH_US);
}

ExpectedTransfer romMutation(uint8_t zoneIndex) {
  const uint8_t value = 0xFFu;
  return expected::pageWrite(
      0x70u, EXPECTED_ROM_REGISTERS[zoneIndex], &value, 1u,
      SpeedMode::HIGH_SPEED, expected::HIGH_SPEED_POST_HIGH_US);
}

ExpectedTransfer freezeObservation(uint8_t addressBits = 0u) {
  return expected::addressOnly(
      expected::rawAddress(expected::FREEZE_ROM_OPCODE,
                           addressBits, false),
      SpeedMode::HIGH_SPEED,
      expected::HIGH_SPEED_POST_HIGH_US);
}

ExpectedTransfer freezeMutation(uint8_t addressBits = 0u) {
  const uint8_t value = 0xAAu;
  return expected::pageWrite(
      expected::rawAddress(expected::FREEZE_ROM_OPCODE,
                           addressBits, false),
      0x55u, &value, 1u, SpeedMode::HIGH_SPEED,
      expected::HIGH_SPEED_POST_HIGH_US);
}

void assertMutationResult(const MutationResult& result,
                          MutationEffect effect,
                          bool alreadyApplied) {
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(effect),
                          static_cast<uint8_t>(result.effect));
  TEST_ASSERT_EQUAL(alreadyApplied, result.alreadyApplied);
}

struct Device {
  uint32_t id;
  SpeedMode speed;

  Config config() const {
    Config value{};
    value.startupSpeed = speed;
    if (speed == SpeedMode::STANDARD_SPEED) {
      value.expectedPart = PartType::AT21CS01;
    }
    return value;
  }
};

constexpr Device DEVICES[] = {{CS01_ID, SpeedMode::HIGH_SPEED},
                              {CS01_ID, SpeedMode::STANDARD_SPEED},
                              {CS11_ID, SpeedMode::HIGH_SPEED}};
constexpr uint8_t LOCK = 0xFFu;  // Other targets are ROM-zone indices 0..3.
enum class Check { DIRECT, PRECHECK, POSTCHECK };
constexpr Check CHECKS[] = {Check::DIRECT, Check::PRECHECK, Check::POSTCHECK};

void checkProtectedAnswer(Driver& driver, uint8_t target, Check check,
                          Status expectedStatus) {
  const SettingsSnapshot before = driver.snapshot();
  bool protectedState = !expectedStatus.ok();
  MutationResult result{};
  if (!expectedStatus.ok()) {
    result = MutationResult{MutationEffect::VERIFIED, true};
  }
  Status status{};
  if (check == Check::DIRECT) {
    status = target == LOCK ? driver.readSecurityLockState(protectedState)
                            : driver.readRomZoneState(target, protectedState);
  } else {
    status = target == LOCK ? driver.permanentlyLockSecurity(result)
                            : driver.permanentlyEnableRomZone(target, result);
  }
  assertStatus(expectedStatus.code, status);
  TEST_ASSERT_EQUAL_INT32(expectedStatus.detail, status.detail);
  if (check == Check::DIRECT) {
    TEST_ASSERT_EQUAL(status.ok(), protectedState);
  } else if (status.ok()) {
    assertMutationResult(result, MutationEffect::VERIFIED,
                         check == Check::PRECHECK);
  } else {
    const MutationEffect effect = check == Check::PRECHECK
        ? MutationEffect::NOT_ATTEMPTED : MutationEffect::ACCEPTED;
    assertMutationResult(result, effect, false);
  }
  const SettingsSnapshot after = driver.snapshot();
  TEST_ASSERT_EQUAL_UINT32(before.totalSuccess + (status.ok() ? 1u : 0u),
                           after.totalSuccess);
  TEST_ASSERT_EQUAL_UINT32(before.totalFailures + (status.ok() ? 0u : 1u),
                           after.totalFailures);
  TEST_ASSERT_TRUE(status.code == after.lastStatusCode);
  TEST_ASSERT_EQUAL_INT32(status.detail, after.lastStatusDetail);
  TEST_ASSERT_EQUAL_HEX32(before.manufacturerId, after.manufacturerId);
}

ExpectedTransfer atSpeed(ExpectedTransfer frame, SpeedMode speed) {
  frame.speed = speed;
  frame.minimumPostTransferHighUs = speed == SpeedMode::HIGH_SPEED ? 160u : 650u;
  return frame;
}

void checkScriptedProtection(Device device, uint8_t target, Check check,
                             const TransferScript* idRead, Status expectedStatus) {
  ScriptedTransport fake;
  Bus bus;
  bindBus(bus, fake);
  Driver driver;
  initializeDriver(driver, bus, fake, device.config(), device.id);
  const size_t start = fake.transferCalls;
  const ExpectedTransfer read = atSpeed(
      target == LOCK ? lockCheck() : romRead(target), device.speed);
  const bool write = check == Check::POSTCHECK;
  if (write) {
    const uint8_t zero = 0x00u;
    TEST_ASSERT_TRUE(fake.queueTransfer(target == LOCK
        ? memoryAddressOnlyOk(read)
        : withExpected(randomReadOk(&zero, 1u), read)));
    queueMutationOk(fake, atSpeed(
        target == LOCK ? lockMutation() : romMutation(target), device.speed));
  }
  const uint8_t ff = 0xFFu;
  TransferScript answer = target == LOCK
      ? memoryAddressNack(read) : withExpected(randomReadOk(&ff, 1u), read);
  if (idRead == nullptr) {
    // An incomplete Check Lock Stop must end the call before the ID read.
    answer.result.stopCompleted = false;
  }
  TEST_ASSERT_TRUE(fake.queueTransfer(answer));
  if (idRead != nullptr) {
    TEST_ASSERT_TRUE(fake.queueTransfer(*idRead));
  }

  checkProtectedAnswer(driver, target, check, expectedStatus);
  const size_t frames = (write ? 3u : 1u) + (idRead != nullptr ? 1u : 0u);
  TEST_ASSERT_EQUAL_UINT32(start + frames, fake.transferCalls);
  TEST_ASSERT_EQUAL_UINT32(start + frames, fake.capturedCount);
  TEST_ASSERT_EQUAL_UINT32(write ? 1u : 0u, fake.eventCountFor(FakeEventKind::TX_DATA));
  TEST_ASSERT_EQUAL_UINT32(write ? 1u : 0u, fake.waitCalls);
  assertOracleClean(fake);
}

void checkManufacturerResponses(uint8_t target) {
  for (const Device device : DEVICES) {
    const ExpectedTransfer frame = expected::directRead(
        0xC1u, 3u, device.speed, device.speed == SpeedMode::HIGH_SPEED ? 160u : 650u);
    for (const Check check : CHECKS) {
      for (const auto code : {TransportCode::NACK, TransportCode::TIMEOUT,
                              TransportCode::LINE_STUCK, TransportCode::IO_ERROR}) {
        TransferScript failure = directReadFailure(code, -4901, frame);
        failure.result.stopCompleted = code == TransportCode::NACK;
        const int32_t detail = code == TransportCode::NACK
            ? makeProtocolDetail(ProtocolPhase::DEVICE_ADDRESS_READ) : -4901;
        checkScriptedProtection(device, target, check, &failure,
                                Status::Error(Err::INDETERMINATE, detail));
      }
      const uint32_t other = device.id == CS01_ID ? CS11_ID : CS01_ID;
      for (const uint32_t id : {other, 0xFFFFFFu}) {
        const auto response = withExpected(manufacturerIdOk(id), frame);
        checkScriptedProtection(device, target, check, &response,
            Status::Error(Err::INDETERMINATE, static_cast<int32_t>(id)));
      }
      // The part must match. The low three revision bits may differ.
      const uint32_t anotherRevision = device.id == CS01_ID ? 0x00D203u : 0x00D385u;
      for (const uint32_t id : {device.id, anotherRevision}) {
        const auto response = withExpected(manufacturerIdOk(id), frame);
        checkScriptedProtection(device, target, check, &response, Status::Ok());
      }
    }
  }
}

void queueLevels(Esp32Transport& backend, std::initializer_list<bool> levels) {
  for (bool high : levels) {
    TEST_ASSERT_TRUE(TestAccess::queueLineLevel(backend, high));
  }
}

enum class Contact { GONE, PRESENT, STOP_LOW };

void queueStateRead(Esp32Transport& backend, uint8_t target, Contact contact,
                    bool protectedState) {
  queueLevels(backend, {true, false});  // Idle and device-address ACK.
  if (target != LOCK) {
    queueLevels(backend, {false, true, false});  // Register ACK, restart, read ACK.
  }
  // With no further samples the released line stays high through the ID read.
  if (contact == Contact::GONE) {
    return;
  }
  const unsigned bits = target == LOCK ? 1u : 8u;
  for (unsigned bit = 0; bit < bits; ++bit) {
    TEST_ASSERT_TRUE(TestAccess::queueLineLevel(backend, protectedState));
  }
  TEST_ASSERT_TRUE(TestAccess::queueLineLevel(backend, contact != Contact::STOP_LOW));
}

void checkSimulatedLine(uint8_t target, Contact contact) {
  for (const Device device : DEVICES) {
    for (const Check check : CHECKS) {
      Esp32Transport backend;
      TestAccess::activateWithoutHardware(backend, -1);
      Bus bus;
      TEST_ASSERT_TRUE(bus.bind(BusConfig{backend.descriptor()}).ok());
      TEST_ASSERT_TRUE(queueCliStartup(backend, device.id));
      if (device.speed == SpeedMode::STANDARD_SPEED) {
        queueLevels(backend, {true, false, true});
      }
      Driver driver;
      TEST_ASSERT_TRUE(driver.begin(bus, device.config()).ok());
      const uint16_t start = TestAccess::lineEventCount(backend);
      const bool write = check == Check::POSTCHECK;
      if (write) {
        queueStateRead(backend, target, Contact::PRESENT, false);
        // Idle, three write ACKs, Stop, end of the write-high hold.
        queueLevels(backend, {true, false, false, false, true, true});
      }
      queueStateRead(backend, target, contact, true);
      Status expectedStatus = Status::Ok();
      if (contact == Contact::PRESENT) {
        TEST_ASSERT_TRUE(queueCliManufacturer(backend, device.id));
      } else {
        const auto phase = contact == Contact::STOP_LOW
            ? ProtocolPhase::STOP : ProtocolPhase::DEVICE_ADDRESS_READ;
        expectedStatus = Status::Error(Err::INDETERMINATE, makeProtocolDetail(phase));
      }
      checkProtectedAnswer(driver, target, check, expectedStatus);

      const BusSnapshot trace = bus.snapshot();
      const TransferResult& answer = contact == Contact::STOP_LOW
          ? trace.lastTransfer : trace.previousTransfer;
      TEST_ASSERT_EQUAL(contact != Contact::STOP_LOW, answer.stopCompleted);
      if (target == LOCK) {
        TEST_ASSERT_TRUE(answer.code == TransportCode::NACK);
        TEST_ASSERT_TRUE(answer.phase == TransferPhase::MEMORY_ADDRESS);
      } else {
        TEST_ASSERT_TRUE(answer.repeatedDeviceAddressAcked);
        TEST_ASSERT_EQUAL_UINT32(1u, answer.dataBytesTransferred);
      }
      if (contact == Contact::GONE) {
        TEST_ASSERT_TRUE(trace.lastTransfer.code == TransportCode::NACK);
        TEST_ASSERT_TRUE(trace.lastTransfer.phase == TransferPhase::DEVICE_ADDRESS_READ);
      }
      TEST_ASSERT_EQUAL_UINT32(write ? 1u : 0u, trace.lastWriteCycle.frame.dataBytesTransferred);
      TEST_ASSERT_EQUAL(write, trace.lastWriteCycle.holdCompleted);

      // Each falling edge starts one bit. Account for all slots, including
      // the failed ID address, so an extra payload or retry cannot hide.
      unsigned slots = 0;
      for (uint16_t i = start; i < TestAccess::lineEventCount(backend); ++i) {
        if (!TestAccess::lineEventReleased(backend, i)) {
          ++slots;
        }
      }
      const unsigned readSlots = target == LOCK ? 18u : 36u;
      const unsigned idSlots = contact == Contact::PRESENT ? 36u
                             : contact == Contact::GONE ? 9u : 0u;
      TEST_ASSERT_EQUAL_UINT32((write ? readSlots + 27u : 0u) + readSlots + idSlots,
                               slots);
      TEST_ASSERT_TRUE(TestAccess::lineReleased(backend));
      TEST_ASSERT_FALSE(TestAccess::testOverflow(backend));
    }
  }
}

}  // namespace

void test_lock_nack_requires_completed_stop() {
  for (const Device device : DEVICES) {
    for (const Check check : CHECKS) {
      checkScriptedProtection(device, LOCK, check, nullptr,
          Status::Error(Err::INDETERMINATE, makeProtocolDetail(ProtocolPhase::STOP)));
    }
  }
}

void test_lock_nack_requires_matching_part() {
  checkManufacturerResponses(LOCK);
}

void test_rom_ff_requires_matching_part() {
  for (uint8_t zone = 0; zone < 4; ++zone) {
    checkManufacturerResponses(zone);
  }
}

void test_lock_stop_low_on_simulated_line() {
  checkSimulatedLine(LOCK, Contact::STOP_LOW);
}

void test_lock_removal_after_address_ack_on_simulated_line() {
  checkSimulatedLine(LOCK, Contact::GONE);
  checkSimulatedLine(LOCK, Contact::PRESENT);
}

void test_rom_removal_after_read_ack_on_simulated_line() {
  for (uint8_t zone = 0; zone < 4; ++zone) {
    checkSimulatedLine(zone, Contact::GONE);
    checkSimulatedLine(zone, Contact::PRESENT);
  }
}

void test_check_lock_frame_and_memory_nack_semantics_are_exact() {
  ScriptedTransport fake;
  Bus bus;
  bindBus(bus, fake);
  Driver driver;
  Config config{};
  config.addressBits = 3;
  initializeDriver(driver, bus, fake, config, CS11_ID);

  const size_t start = fake.transferCalls;
  TEST_ASSERT_TRUE(fake.queueTransfer(memoryAddressOnlyOk(lockCheck(3u))));
  bool locked = true;
  TEST_ASSERT_TRUE(driver.readSecurityLockState(locked).ok());
  TEST_ASSERT_FALSE(locked);
  TEST_ASSERT_EQUAL_UINT32(start + 1u, fake.transferCalls);
  const CapturedTransfer& unlocked = fake.captured[fake.capturedCount - 1u];
  TEST_ASSERT_EQUAL_HEX8(0x26u, unlocked.deviceAddress);
  TEST_ASSERT_TRUE(unlocked.hasMemoryAddress);
  TEST_ASSERT_EQUAL_HEX8(0x60u, unlocked.memoryAddress);
  TEST_ASSERT_EQUAL_UINT32(0, unlocked.txLength);
  TEST_ASSERT_FALSE(unlocked.hasRepeatedStart);
  TEST_ASSERT_EQUAL_UINT32(0, unlocked.rxLength);

  TEST_ASSERT_TRUE(fake.queueTransfer(memoryAddressNack(lockCheck(3u))));
  TEST_ASSERT_TRUE(fake.queueTransfer(manufacturerIdOk(CS11_ID, 3u)));
  TEST_ASSERT_TRUE(driver.readSecurityLockState(locked).ok());
  TEST_ASSERT_TRUE(locked);
  TEST_ASSERT_EQUAL_UINT32(start + 3u, fake.transferCalls);
  TEST_ASSERT_EQUAL_HEX8(0xC7u, fake.captured[start + 2u].deviceAddress);
  TEST_ASSERT_EQUAL_UINT8(
      static_cast<uint8_t>(TransportCode::NACK),
      static_cast<uint8_t>(bus.snapshot().previousTransfer.code));
  TEST_ASSERT_EQUAL_UINT8(
      static_cast<uint8_t>(TransferPhase::MEMORY_ADDRESS),
      static_cast<uint8_t>(bus.snapshot().previousTransfer.phase));

  TEST_ASSERT_TRUE(fake.queueTransfer(deviceAddressNack(lockCheck(3u))));
  locked = true;
  const Status status = driver.readSecurityLockState(locked);
  assertStatus(Err::NACK_DEVICE_ADDRESS, status);
  TEST_ASSERT_FALSE(locked);
  TEST_ASSERT_EQUAL_UINT32(start + 4u, fake.transferCalls);
  assertOracleClean(fake);

  Driver unbound;
  locked = true;
  assertStatus(Err::NOT_BOUND, unbound.readSecurityLockState(locked));
  TEST_ASSERT_FALSE(locked);
}

void test_lock_mutation_already_verified_mismatch_and_hold_ambiguity() {
  {
    ScriptedTransport fake;
    Bus bus;
    bindBus(bus, fake);
    Driver driver;
    initializeDriver(driver, bus, fake, Config{}, CS11_ID);
    TEST_ASSERT_TRUE(fake.queueTransfer(memoryAddressNack(lockCheck())));
    TEST_ASSERT_TRUE(fake.queueTransfer(manufacturerIdOk(CS11_ID)));
    const size_t firstCapture = fake.capturedCount;
    const size_t firstTransferCalls = fake.transferCalls;
    const SettingsSnapshot before = driver.snapshot();
    MutationResult result{};
    TEST_ASSERT_TRUE(driver.permanentlyLockSecurity(result).ok());
    assertMutationResult(result, MutationEffect::VERIFIED, true);
    TEST_ASSERT_EQUAL_UINT32(firstCapture + 2u, fake.capturedCount);
    TEST_ASSERT_EQUAL_UINT32(firstTransferCalls + 2u, fake.transferCalls);
    TEST_ASSERT_EQUAL_UINT32(before.totalSuccess + 1u,
                             driver.snapshot().totalSuccess);
    TEST_ASSERT_FALSE(fake.overflow);
  }

  {
    ScriptedTransport fake;
    Bus bus;
    bindBus(bus, fake);
    Driver driver;
    initializeDriver(driver, bus, fake, Config{}, CS11_ID);
    TEST_ASSERT_TRUE(fake.queueTransfer(memoryAddressOnlyOk(lockCheck())));
    queueMutationOk(fake, lockMutation());
    TEST_ASSERT_TRUE(fake.queueTransfer(memoryAddressNack(lockCheck())));
    TEST_ASSERT_TRUE(fake.queueTransfer(manufacturerIdOk(CS11_ID)));
    const size_t firstCapture = fake.capturedCount;
    MutationResult result{};
    TEST_ASSERT_TRUE(driver.permanentlyLockSecurity(result).ok());
    assertMutationResult(result, MutationEffect::VERIFIED, false);
    TEST_ASSERT_EQUAL_UINT32(firstCapture + 4u, fake.capturedCount);
    const CapturedTransfer& mutation = fake.captured[firstCapture + 1u];
    TEST_ASSERT_EQUAL_HEX8(0x20u, mutation.deviceAddress);
    TEST_ASSERT_TRUE(mutation.hasMemoryAddress);
    TEST_ASSERT_EQUAL_HEX8(0x60u, mutation.memoryAddress);
    TEST_ASSERT_EQUAL_UINT32(1, mutation.txLength);
    TEST_ASSERT_EQUAL_HEX8(0x00u, mutation.txData[0]);
    TEST_ASSERT_EQUAL_UINT32(1, fake.waitCalls);
    TEST_ASSERT_EQUAL_UINT32(fake.waitWrite, fake.waitRead);
    TEST_ASSERT_FALSE(fake.overflow);
  }

  {
    ScriptedTransport fake;
    Bus bus;
    bindBus(bus, fake);
    Driver driver;
    initializeDriver(driver, bus, fake, Config{}, CS11_ID);
    TEST_ASSERT_TRUE(fake.queueTransfer(memoryAddressOnlyOk(lockCheck())));
    queueMutationOk(fake, lockMutation());
    TEST_ASSERT_TRUE(fake.queueTransfer(memoryAddressOnlyOk(lockCheck())));
    MutationResult result{};
    const Status status = driver.permanentlyLockSecurity(result);
    assertStatus(Err::VERIFY_MISMATCH, status);
    assertMutationResult(result, MutationEffect::ACCEPTED, false);
    TEST_ASSERT_EQUAL_UINT32(1, fake.waitCalls);
    TEST_ASSERT_EQUAL_UINT32(fake.waitWrite, fake.waitRead);
    TEST_ASSERT_FALSE(fake.overflow);
  }

  {
    ScriptedTransport fake;
    Bus bus;
    bindBus(bus, fake);
    Driver driver;
    initializeDriver(driver, bus, fake, Config{}, CS11_ID);
    TEST_ASSERT_TRUE(fake.queueTransfer(memoryAddressOnlyOk(lockCheck())));
    TEST_ASSERT_TRUE(fake.queueTransfer(mutationWriteOk(lockMutation())));
    TEST_ASSERT_TRUE(fake.queueWait(
        mutationWaitFailure(TransportCode::LINE_STUCK, 4101)));
    const size_t firstCapture = fake.capturedCount;
    const size_t firstTransferCalls = fake.transferCalls;
    MutationResult result{};
    const Status status = driver.permanentlyLockSecurity(result);
    assertStatus(Err::LINE_STUCK, status);
    assertMutationResult(result, MutationEffect::MAY_HAVE_COMMITTED, false);
    TEST_ASSERT_EQUAL_UINT32(firstCapture + 2u, fake.capturedCount);
    TEST_ASSERT_EQUAL_UINT32(firstTransferCalls + 2u, fake.transferCalls);
    TEST_ASSERT_EQUAL_UINT32(fake.transferWrite, fake.transferRead);
    TEST_ASSERT_EQUAL_UINT32(fake.waitWrite, fake.waitRead);
    TEST_ASSERT_FALSE(fake.overflow);
  }
}

void test_lock_postcheck_failure_preserves_accepted_and_exact_status() {
  ScriptedTransport fake;
  Bus bus;
  bindBus(bus, fake);
  Driver driver;
  initializeDriver(driver, bus, fake, Config{}, CS11_ID);
  TEST_ASSERT_TRUE(fake.queueTransfer(memoryAddressOnlyOk(lockCheck())));
  queueMutationOk(fake, lockMutation());
  TransferScript failure{};
  failure.result.code = TransportCode::TIMEOUT;
  failure.result.phase = TransferPhase::MEMORY_ADDRESS;
  failure.result.detail = 4201;
  failure.result.firstDeviceAddressAcked = true;
  failure.expected = lockCheck();
  TEST_ASSERT_TRUE(fake.queueTransfer(failure));

  MutationResult result{};
  const Status status = driver.permanentlyLockSecurity(result);
  assertStatus(Err::TRANSPORT_TIMEOUT, status);
  TEST_ASSERT_EQUAL_INT32(4201, status.detail);
  assertMutationResult(result, MutationEffect::ACCEPTED, false);
  TEST_ASSERT_EQUAL_UINT32(1, fake.waitCalls);
  TEST_ASSERT_EQUAL_UINT32(fake.waitWrite, fake.waitRead);
  TEST_ASSERT_FALSE(fake.overflow);
}

void test_rom_zone_read_mappings_and_invalid_values_are_exact() {
  ScriptedTransport fake;
  Bus bus;
  bindBus(bus, fake);
  Driver driver;
  initializeDriver(driver, bus, fake, Config{}, CS11_ID);

  for (uint8_t zone = 0; zone < 4; ++zone) {
    const size_t start = fake.transferCalls;
    const uint8_t disabled = 0;
    TEST_ASSERT_TRUE(fake.queueTransfer(withExpected(
        randomReadOk(&disabled, 1u), romRead(zone))));
    bool enabled = true;
    TEST_ASSERT_TRUE(driver.readRomZoneState(zone, enabled).ok());
    TEST_ASSERT_FALSE(enabled);
    TEST_ASSERT_EQUAL_UINT32(start + 1u, fake.transferCalls);
    const CapturedTransfer& first = fake.captured[fake.capturedCount - 1u];
    TEST_ASSERT_EQUAL_HEX8(0x70u, first.deviceAddress);
    TEST_ASSERT_EQUAL_HEX8(EXPECTED_ROM_REGISTERS[zone],
                           first.memoryAddress);
    TEST_ASSERT_EQUAL_HEX8(0x71u, first.repeatedDeviceAddress);

    const uint8_t enabledValue = 0xFFu;
    TEST_ASSERT_TRUE(fake.queueTransfer(withExpected(
        randomReadOk(&enabledValue, 1u), romRead(zone))));
    TEST_ASSERT_TRUE(fake.queueTransfer(manufacturerIdOk(CS11_ID)));
    TEST_ASSERT_TRUE(driver.readRomZoneState(zone, enabled).ok());
    TEST_ASSERT_TRUE(enabled);
    TEST_ASSERT_EQUAL_UINT32(start + 3u, fake.transferCalls);
  }

  const size_t beforeInvalid = fake.transferCalls;
  const uint8_t invalid = 0x7Eu;
  TEST_ASSERT_TRUE(fake.queueTransfer(withExpected(
      randomReadOk(&invalid, 1u), romRead(0u))));
  bool enabled = true;
  const Status status = driver.readRomZoneState(0, enabled);
  assertStatus(Err::VERIFY_MISMATCH, status);
  TEST_ASSERT_EQUAL_INT32(0x7E, status.detail);
  TEST_ASSERT_FALSE(enabled);
  TEST_ASSERT_EQUAL_UINT32(beforeInvalid + 1u, fake.transferCalls);
  assertOracleClean(fake);

  const size_t transfers = fake.transferCalls;
  enabled = true;
  assertStatus(Err::INVALID_PARAM, driver.readRomZoneState(4, enabled));
  enabled = true;
  assertStatus(Err::INVALID_PARAM,
               driver.readRomZoneState(0xFFu, enabled));
  TEST_ASSERT_FALSE(enabled);
  TEST_ASSERT_EQUAL_UINT32(transfers, fake.transferCalls);
}

void test_rom_zone_mutation_outcomes_and_one_health_update_are_exact() {
  {
    ScriptedTransport fake;
    Bus bus;
    bindBus(bus, fake);
    Driver driver;
    initializeDriver(driver, bus, fake, Config{}, CS11_ID);
    const uint8_t enabled = 0xFFu;
    TEST_ASSERT_TRUE(fake.queueTransfer(withExpected(
        randomReadOk(&enabled, 1u), romRead(2u))));
    TEST_ASSERT_TRUE(fake.queueTransfer(manufacturerIdOk(CS11_ID)));
    const size_t firstTransferCalls = fake.transferCalls;
    MutationResult result{};
    TEST_ASSERT_TRUE(driver.permanentlyEnableRomZone(2, result).ok());
    assertMutationResult(result, MutationEffect::VERIFIED, true);
    TEST_ASSERT_EQUAL_UINT32(3, fake.capturedCount);
    TEST_ASSERT_EQUAL_UINT32(firstTransferCalls + 2u, fake.transferCalls);
    TEST_ASSERT_FALSE(fake.overflow);
  }

  {
    ScriptedTransport fake;
    Bus bus;
    bindBus(bus, fake);
    Driver driver;
    initializeDriver(driver, bus, fake, Config{}, CS11_ID);
    const uint8_t disabled = 0;
    const uint8_t enabled = 0xFFu;
    TEST_ASSERT_TRUE(fake.queueTransfer(withExpected(
        randomReadOk(&disabled, 1u), romRead(3u))));
    queueMutationOk(fake, romMutation(3u));
    TEST_ASSERT_TRUE(fake.queueTransfer(withExpected(
        randomReadOk(&enabled, 1u), romRead(3u))));
    TEST_ASSERT_TRUE(fake.queueTransfer(manufacturerIdOk(CS11_ID)));
    const size_t firstCapture = fake.capturedCount;
    const SettingsSnapshot before = driver.snapshot();
    MutationResult result{};
    TEST_ASSERT_TRUE(driver.permanentlyEnableRomZone(3, result).ok());
    assertMutationResult(result, MutationEffect::VERIFIED, false);
    TEST_ASSERT_EQUAL_UINT32(firstCapture + 4u, fake.capturedCount);
    TEST_ASSERT_EQUAL_UINT32(before.totalSuccess + 1u,
                             driver.snapshot().totalSuccess);
    const CapturedTransfer& mutation = fake.captured[firstCapture + 1u];
    TEST_ASSERT_EQUAL_HEX8(0x70u, mutation.deviceAddress);
    TEST_ASSERT_EQUAL_HEX8(0x08u, mutation.memoryAddress);
    TEST_ASSERT_EQUAL_UINT32(1, mutation.txLength);
    TEST_ASSERT_EQUAL_HEX8(0xFFu, mutation.txData[0]);
    TEST_ASSERT_EQUAL_UINT32(1, fake.waitCalls);
    TEST_ASSERT_EQUAL_UINT32(fake.waitWrite, fake.waitRead);
    TEST_ASSERT_FALSE(fake.overflow);
  }

  {
    ScriptedTransport fake;
    Bus bus;
    bindBus(bus, fake);
    Driver driver;
    initializeDriver(driver, bus, fake, Config{}, CS11_ID);
    const uint8_t disabled = 0;
    TEST_ASSERT_TRUE(fake.queueTransfer(withExpected(
        randomReadOk(&disabled, 1u), romRead(0u))));
    TEST_ASSERT_TRUE(fake.queueTransfer(mutationDataFailure(
        TransportCode::IO_ERROR, 4301, true, romMutation(0u))));
    TEST_ASSERT_TRUE(fake.queueWait(mutationWaitOk()));
    const size_t firstTransferCalls = fake.transferCalls;
    MutationResult result{};
    const Status status = driver.permanentlyEnableRomZone(0, result);
    assertStatus(Err::IO_ERROR, status);
    assertMutationResult(result, MutationEffect::MAY_HAVE_COMMITTED, false);
    TEST_ASSERT_EQUAL_UINT32(firstTransferCalls + 2u, fake.transferCalls);
    TEST_ASSERT_EQUAL_UINT32(fake.transferWrite, fake.transferRead);
    TEST_ASSERT_EQUAL_UINT32(fake.waitWrite, fake.waitRead);
    TEST_ASSERT_FALSE(fake.overflow);
  }

  {
    ScriptedTransport fake;
    Bus bus;
    bindBus(bus, fake);
    Driver driver;
    initializeDriver(driver, bus, fake, Config{}, CS11_ID);
    const size_t transfers = fake.transferCalls;
    MutationResult result{MutationEffect::VERIFIED, true};
    assertStatus(Err::INVALID_PARAM,
                 driver.permanentlyEnableRomZone(4, result));
    assertMutationResult(result, MutationEffect::NOT_ATTEMPTED, false);
    result = MutationResult{MutationEffect::VERIFIED, true};
    assertStatus(Err::INVALID_PARAM,
                 driver.permanentlyEnableRomZone(0xFFu, result));
    assertMutationResult(result, MutationEffect::NOT_ATTEMPTED, false);
    TEST_ASSERT_EQUAL_UINT32(transfers, fake.transferCalls);
  }
}

void test_rom_postcheck_mismatch_and_failure_preserve_accepted() {
  const uint8_t disabled = 0;
  for (uint8_t scenario = 0; scenario < 2; ++scenario) {
    ScriptedTransport fake;
    Bus bus;
    bindBus(bus, fake);
    Driver driver;
    initializeDriver(driver, bus, fake, Config{}, CS11_ID);
    TEST_ASSERT_TRUE(fake.queueTransfer(withExpected(
        randomReadOk(&disabled, 1u), romRead(1u))));
    queueMutationOk(fake, romMutation(1u));
    if (scenario == 0) {
      TEST_ASSERT_TRUE(fake.queueTransfer(withExpected(
          randomReadOk(&disabled, 1u), romRead(1u))));
    } else {
      TransferScript failure{};
      failure.result.code = TransportCode::LINE_STUCK;
      failure.result.phase = TransferPhase::DATA_READ;
      failure.result.detail = 4401;
      failure.result.dataBytesTransferred = 0;
      failure.result.firstDeviceAddressAcked = true;
      failure.result.memoryAddressAcked = true;
      failure.result.repeatedDeviceAddressAcked = true;
      failure.expected = romRead(1u);
      TEST_ASSERT_TRUE(fake.queueTransfer(failure));
    }

    MutationResult result{};
    const Status status = driver.permanentlyEnableRomZone(1, result);
    assertStatus(scenario == 0 ? Err::VERIFY_MISMATCH : Err::LINE_STUCK,
                 status);
    TEST_ASSERT_EQUAL_INT32(scenario == 0 ? 0 : 4401, status.detail);
    assertMutationResult(result, MutationEffect::ACCEPTED, false);
    TEST_ASSERT_EQUAL_UINT32(1, fake.waitCalls);
    TEST_ASSERT_EQUAL_UINT32(fake.waitWrite, fake.waitRead);
    TEST_ASSERT_FALSE(fake.overflow);
  }
}

void test_freeze_observation_ack_is_early_stop_and_mutation_address_nack_is_indeterminate() {
  ScriptedTransport fake;
  Bus bus;
  bindBus(bus, fake);
  Driver driver;
  initializeDriver(driver, bus, fake, Config{}, CS11_ID);
  TEST_ASSERT_TRUE(fake.queueTransfer(withExpected(
      addressOnlyOk(), freezeObservation())));
  TEST_ASSERT_TRUE(fake.queueTransfer(deviceAddressNack(freezeMutation())));
  const size_t firstCapture = fake.capturedCount;
  const size_t firstTransferCalls = fake.transferCalls;

  MutationResult result{};
  const Status status = driver.permanentlyFreezeRomZones(result);
  assertStatus(Err::INDETERMINATE, status);
  assertMutationResult(result, MutationEffect::NOT_ATTEMPTED, false);
  TEST_ASSERT_EQUAL_UINT32(firstCapture + 2u, fake.capturedCount);
  TEST_ASSERT_EQUAL_UINT32(firstTransferCalls + 2u, fake.transferCalls);
  TEST_ASSERT_TRUE(bus.snapshot().previousTransfer.stopCompleted);
  TEST_ASSERT_EQUAL_UINT8(
      static_cast<uint8_t>(TransportCode::OK),
      static_cast<uint8_t>(bus.snapshot().previousTransfer.code));
  const CapturedTransfer& observation = fake.captured[firstCapture];
  TEST_ASSERT_EQUAL_HEX8(0x10u, observation.deviceAddress);
  TEST_ASSERT_FALSE(observation.hasMemoryAddress);
  TEST_ASSERT_EQUAL_UINT32(0, observation.txLength);
  TEST_ASSERT_EQUAL_UINT32(0, observation.rxLength);
  const CapturedTransfer& mutation = fake.captured[firstCapture + 1u];
  TEST_ASSERT_EQUAL_HEX8(0x10u, mutation.deviceAddress);
  TEST_ASSERT_TRUE(mutation.hasMemoryAddress);
  TEST_ASSERT_EQUAL_HEX8(0x55u, mutation.memoryAddress);
  TEST_ASSERT_EQUAL_UINT32(1, mutation.txLength);
  TEST_ASSERT_EQUAL_HEX8(0xAAu, mutation.txData[0]);
  TEST_ASSERT_FALSE(fake.overflow);
}

void test_freeze_observation_liveness_confirms_only_matching_part() {
  {
    ScriptedTransport fake;
    Bus bus;
    bindBus(bus, fake);
    Driver driver;
    initializeDriver(driver, bus, fake, Config{}, CS11_ID);
    TEST_ASSERT_TRUE(fake.queueTransfer(
        deviceAddressNack(freezeObservation())));
    TEST_ASSERT_TRUE(fake.queueTransfer(manufacturerIdOk(CS11_ID)));
    const size_t firstCapture = fake.capturedCount;
    const size_t firstTransferCalls = fake.transferCalls;
    MutationResult result{};
    TEST_ASSERT_TRUE(driver.permanentlyFreezeRomZones(result).ok());
    assertMutationResult(result, MutationEffect::VERIFIED, true);
    TEST_ASSERT_EQUAL_UINT32(firstCapture + 2u, fake.capturedCount);
    TEST_ASSERT_EQUAL_UINT32(firstTransferCalls + 2u, fake.transferCalls);
    TEST_ASSERT_EQUAL_HEX8(0xC1u,
                           fake.captured[firstCapture + 1u].deviceAddress);
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(TransportCode::NACK),
        static_cast<uint8_t>(bus.snapshot().previousTransfer.code));
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(TransportCode::OK),
        static_cast<uint8_t>(bus.snapshot().lastTransfer.code));
    TEST_ASSERT_FALSE(fake.overflow);
  }

  for (uint8_t scenario = 0; scenario < 2; ++scenario) {
    ScriptedTransport fake;
    Bus bus;
    bindBus(bus, fake);
    Driver driver;
    initializeDriver(driver, bus, fake, Config{}, CS11_ID);
    TEST_ASSERT_TRUE(fake.queueTransfer(
        deviceAddressNack(freezeObservation())));
    if (scenario == 0) {
      TEST_ASSERT_TRUE(fake.queueTransfer(
          directReadFailure(
              TransportCode::TIMEOUT, 4501,
              expected::directRead(
                  0xC1u, 3u, SpeedMode::HIGH_SPEED,
                  expected::HIGH_SPEED_POST_HIGH_US))));
    } else {
      TEST_ASSERT_TRUE(fake.queueTransfer(manufacturerIdOk(CS01_ID)));
    }
    const size_t firstTransferCalls = fake.transferCalls;
    MutationResult result{};
    const Status status = driver.permanentlyFreezeRomZones(result);
    assertStatus(Err::INDETERMINATE, status);
    assertMutationResult(result, MutationEffect::NOT_ATTEMPTED, false);
    TEST_ASSERT_EQUAL_UINT32(firstTransferCalls + 2u, fake.transferCalls);
    TEST_ASSERT_EQUAL_UINT32(fake.transferWrite, fake.transferRead);
    TEST_ASSERT_FALSE(fake.overflow);
  }
}

void test_freeze_complete_frame_and_confirmed_postcheck_are_exact() {
  ScriptedTransport fake;
  Bus bus;
  bindBus(bus, fake);
  Driver driver;
  Config config{};
  config.addressBits = 2;
  initializeDriver(driver, bus, fake, config, CS11_ID);
  TEST_ASSERT_TRUE(fake.queueTransfer(withExpected(
      addressOnlyOk(), freezeObservation(2u))));
  queueMutationOk(fake, freezeMutation(2u));
  TEST_ASSERT_TRUE(fake.queueTransfer(
      deviceAddressNack(freezeObservation(2u))));
  TEST_ASSERT_TRUE(fake.queueTransfer(manufacturerIdOk(CS11_ID, 2u)));
  const size_t firstCapture = fake.capturedCount;
  const SettingsSnapshot before = driver.snapshot();

  MutationResult result{};
  TEST_ASSERT_TRUE(driver.permanentlyFreezeRomZones(result).ok());
  assertMutationResult(result, MutationEffect::VERIFIED, false);
  TEST_ASSERT_EQUAL_UINT32(firstCapture + 4u, fake.capturedCount);
  const CapturedTransfer& mutation = fake.captured[firstCapture + 1u];
  TEST_ASSERT_EQUAL_HEX8(0x14u, mutation.deviceAddress);
  TEST_ASSERT_TRUE(mutation.hasMemoryAddress);
  TEST_ASSERT_EQUAL_HEX8(0x55u, mutation.memoryAddress);
  TEST_ASSERT_EQUAL_UINT32(1, mutation.txLength);
  TEST_ASSERT_EQUAL_HEX8(0xAAu, mutation.txData[0]);
  TEST_ASSERT_EQUAL_UINT32(before.totalSuccess + 1u,
                           driver.snapshot().totalSuccess);
  TEST_ASSERT_EQUAL_UINT32(1, fake.waitCalls);
  TEST_ASSERT_EQUAL_UINT32(fake.waitWrite, fake.waitRead);
  TEST_ASSERT_FALSE(fake.overflow);
  for (size_t index = firstCapture; index < fake.capturedCount; ++index) {
    const uint8_t address = fake.captured[index].deviceAddress;
    TEST_ASSERT_FALSE((address & 0xF1u) == 0x11u);
  }
}

void test_freeze_accepted_postcheck_mismatch_and_failures_stay_accepted() {
  for (uint8_t scenario = 0; scenario < 3; ++scenario) {
    ScriptedTransport fake;
    Bus bus;
    bindBus(bus, fake);
    Driver driver;
    initializeDriver(driver, bus, fake, Config{}, CS11_ID);
    TEST_ASSERT_TRUE(fake.queueTransfer(withExpected(
        addressOnlyOk(), freezeObservation())));
    queueMutationOk(fake, freezeMutation());
    Err expected = Err::VERIFY_MISMATCH;
    if (scenario == 0) {
      TEST_ASSERT_TRUE(fake.queueTransfer(withExpected(
          addressOnlyOk(), freezeObservation())));
    } else if (scenario == 1) {
      TEST_ASSERT_TRUE(fake.queueTransfer(
          deviceAddressNack(freezeObservation())));
      TEST_ASSERT_TRUE(fake.queueTransfer(
          directReadFailure(
              TransportCode::IO_ERROR, 4601,
              expected::directRead(
                  0xC1u, 3u, SpeedMode::HIGH_SPEED,
                  expected::HIGH_SPEED_POST_HIGH_US))));
      expected = Err::INDETERMINATE;
    } else {
      TransferScript failure{};
      failure.result.code = TransportCode::TIMEOUT;
      failure.result.phase = TransferPhase::DEVICE_ADDRESS_WRITE;
      failure.result.detail = 4602;
      failure.expected = freezeObservation();
      TEST_ASSERT_TRUE(fake.queueTransfer(failure));
      expected = Err::TRANSPORT_TIMEOUT;
    }

    MutationResult result{};
    const Status status = driver.permanentlyFreezeRomZones(result);
    assertStatus(expected, status);
    const int32_t expectedDetail =
        scenario == 0 ? 0 : (scenario == 1 ? 4601 : 4602);
    TEST_ASSERT_EQUAL_INT32(expectedDetail, status.detail);
    assertMutationResult(result, MutationEffect::ACCEPTED, false);
    TEST_ASSERT_EQUAL_UINT32(1, fake.waitCalls);
    TEST_ASSERT_EQUAL_UINT32(fake.waitWrite, fake.waitRead);
    TEST_ASSERT_FALSE(fake.overflow);
  }
}

void test_freeze_first_data_nack_has_no_hold_or_effect() {
  ScriptedTransport fake;
  Bus bus;
  bindBus(bus, fake);
  Driver driver;
  initializeDriver(driver, bus, fake, Config{}, CS11_ID);
  TEST_ASSERT_TRUE(fake.queueTransfer(withExpected(
      addressOnlyOk(), freezeObservation())));
  TEST_ASSERT_TRUE(fake.queueTransfer(
      mutationDataFailure(TransportCode::NACK, 0, false,
                          freezeMutation())));
  const size_t waits = fake.waitCalls;
  const size_t transferCalls = fake.transferCalls;

  MutationResult result{};
  const Status status = driver.permanentlyFreezeRomZones(result);
  assertStatus(Err::NACK_DATA, status);
  assertMutationResult(result, MutationEffect::NOT_ATTEMPTED, false);
  TEST_ASSERT_EQUAL_UINT32(waits, fake.waitCalls);
  TEST_ASSERT_EQUAL_UINT32(transferCalls + 2u, fake.transferCalls);
  TEST_ASSERT_EQUAL_UINT32(fake.transferWrite, fake.transferRead);
  TEST_ASSERT_FALSE(fake.overflow);

  ScriptedTransport malformedFake;
  Bus malformedBus;
  bindBus(malformedBus, malformedFake);
  Driver malformedDriver;
  initializeDriver(malformedDriver, malformedBus, malformedFake, Config{},
                   CS11_ID);
  TEST_ASSERT_TRUE(malformedFake.queueTransfer(withExpected(
      addressOnlyOk(), freezeObservation())));
  TransferScript malformed{};
  malformed.expected = freezeMutation();
  malformed.result.code = TransportCode::TIMEOUT;
  malformed.result.phase = TransferPhase::START;
  malformed.result.detail = 4699;
  malformed.result.currentWriteByteMayBeAccepted = true;
  TEST_ASSERT_TRUE(malformedFake.queueTransfer(malformed));

  MutationResult malformedResult{MutationEffect::VERIFIED, true};
  const Status malformedStatus =
      malformedDriver.permanentlyFreezeRomZones(malformedResult);
  assertStatus(Err::IO_ERROR, malformedStatus);
  TEST_ASSERT_EQUAL_INT32(4699, malformedStatus.detail);
  assertMutationResult(malformedResult, MutationEffect::NOT_ATTEMPTED, false);
  TEST_ASSERT_FALSE(malformedBus.snapshot().lastWriteCycle.holdRequired);
  TEST_ASSERT_EQUAL_UINT32(0u, malformedFake.waitCalls);
  assertOracleClean(malformedFake);

  ScriptedTransport ambiguousFake;
  Bus ambiguousBus;
  bindBus(ambiguousBus, ambiguousFake);
  Driver ambiguousDriver;
  initializeDriver(ambiguousDriver, ambiguousBus, ambiguousFake, Config{},
                   CS11_ID);
  TEST_ASSERT_TRUE(ambiguousFake.queueTransfer(withExpected(
      addressOnlyOk(), freezeObservation())));
  TransferScript ambiguous{};
  ambiguous.expected = freezeMutation();
  ambiguous.result.code = TransportCode::TIMEOUT;
  ambiguous.result.phase = TransferPhase::DATA_WRITE;
  ambiguous.result.detail = 4700;
  ambiguous.result.currentWriteByteMayBeAccepted = true;
  TEST_ASSERT_TRUE(ambiguousFake.queueTransfer(ambiguous));
  TEST_ASSERT_TRUE(ambiguousFake.queueWait(mutationWaitOk()));

  MutationResult ambiguousResult{};
  const Status ambiguousStatus =
      ambiguousDriver.permanentlyFreezeRomZones(ambiguousResult);
  assertStatus(Err::IO_ERROR, ambiguousStatus);
  TEST_ASSERT_EQUAL_INT32(4700, ambiguousStatus.detail);
  assertMutationResult(ambiguousResult,
                       MutationEffect::MAY_HAVE_COMMITTED, false);
  TEST_ASSERT_TRUE(ambiguousBus.snapshot().lastWriteCycle.holdRequired);
  TEST_ASSERT_TRUE(ambiguousBus.snapshot().lastWriteCycle.holdCompleted);
  TEST_ASSERT_EQUAL_UINT32(1u, ambiguousFake.waitCalls);
  assertOracleClean(ambiguousFake);
}

void test_freeze_uncertain_payload_is_held_ambiguous_and_not_replayed() {
  ScriptedTransport fake;
  Bus bus;
  bindBus(bus, fake);
  Driver driver;
  initializeDriver(driver, bus, fake, Config{}, CS11_ID);
  TEST_ASSERT_TRUE(fake.queueTransfer(withExpected(
      addressOnlyOk(), freezeObservation())));
  TEST_ASSERT_TRUE(fake.queueTransfer(
      mutationDataFailure(TransportCode::TIMEOUT, 4701, true,
                          freezeMutation())));
  TEST_ASSERT_TRUE(fake.queueWait(mutationWaitOk()));
  const size_t firstCapture = fake.capturedCount;
  const size_t firstTransferCalls = fake.transferCalls;

  MutationResult result{};
  const Status status = driver.permanentlyFreezeRomZones(result);
  assertStatus(Err::TRANSPORT_TIMEOUT, status);
  TEST_ASSERT_EQUAL_INT32(4701, status.detail);
  assertMutationResult(result, MutationEffect::MAY_HAVE_COMMITTED, false);
  TEST_ASSERT_EQUAL_UINT32(firstCapture + 2u, fake.capturedCount);
  TEST_ASSERT_EQUAL_UINT32(firstTransferCalls + 2u, fake.transferCalls);
  TEST_ASSERT_EQUAL_UINT32(1, fake.waitCalls);
  TEST_ASSERT_EQUAL_UINT32(fake.transferWrite, fake.transferRead);
  TEST_ASSERT_EQUAL_UINT32(fake.waitWrite, fake.waitRead);
  TEST_ASSERT_FALSE(fake.overflow);
}

void test_freeze_observation_is_not_cached_between_calls() {
  ScriptedTransport fake;
  Bus bus;
  bindBus(bus, fake);
  Driver driver;
  initializeDriver(driver, bus, fake, Config{}, CS11_ID);
  TEST_ASSERT_TRUE(fake.queueTransfer(
      deviceAddressNack(freezeObservation())));
  TEST_ASSERT_TRUE(fake.queueTransfer(manufacturerIdOk(CS11_ID)));
  MutationResult result{};
  TEST_ASSERT_TRUE(driver.permanentlyFreezeRomZones(result).ok());
  assertMutationResult(result, MutationEffect::VERIFIED, true);
  const size_t afterFirst = fake.capturedCount;

  TEST_ASSERT_TRUE(fake.queueTransfer(withExpected(
      addressOnlyOk(), freezeObservation())));
  TEST_ASSERT_TRUE(fake.queueTransfer(deviceAddressNack(freezeMutation())));
  const Status status = driver.permanentlyFreezeRomZones(result);
  assertStatus(Err::INDETERMINATE, status);
  assertMutationResult(result, MutationEffect::NOT_ATTEMPTED, false);
  TEST_ASSERT_EQUAL_UINT32(afterFirst + 2u, fake.capturedCount);
  TEST_ASSERT_EQUAL_UINT32(fake.transferWrite, fake.transferRead);
  TEST_ASSERT_FALSE(fake.overflow);
}

void test_mutation_results_reset_before_state_failures() {
  Driver driver;
  MutationResult result{MutationEffect::VERIFIED, true};
  assertStatus(Err::NOT_BOUND, driver.permanentlyLockSecurity(result));
  assertMutationResult(result, MutationEffect::NOT_ATTEMPTED, false);
  result = MutationResult{MutationEffect::VERIFIED, true};
  assertStatus(Err::NOT_BOUND,
               driver.permanentlyEnableRomZone(0, result));
  assertMutationResult(result, MutationEffect::NOT_ATTEMPTED, false);
  result = MutationResult{MutationEffect::VERIFIED, true};
  assertStatus(Err::NOT_BOUND, driver.permanentlyFreezeRomZones(result));
  assertMutationResult(result, MutationEffect::NOT_ATTEMPTED, false);
}

void test_rom_and_freeze_transport_fault_matrix_tracks_once() {
  static constexpr TransportCode CODES[] = {
      TransportCode::TIMEOUT, TransportCode::LINE_STUCK,
      TransportCode::IO_ERROR};
  static constexpr Err ERRORS[] = {
      Err::TRANSPORT_TIMEOUT, Err::LINE_STUCK, Err::IO_ERROR};
  for (size_t index = 0u; index < 3u; ++index) {
    const int32_t detail = static_cast<int32_t>(4800u + index * 10u);
    {
      ScriptedTransport fake;
      Bus bus;
      bindBus(bus, fake);
      Driver driver;
      initializeDriver(driver, bus, fake, Config{}, CS11_ID);
      const SettingsSnapshot before = driver.snapshot();
      TransferScript failure{};
      failure.expected = romRead(0u);
      failure.result.code = CODES[index];
      failure.result.phase = TransferPhase::START;
      failure.result.detail = detail;
      TEST_ASSERT_TRUE(fake.queueTransfer(failure));
      bool enabled = true;
      assertStatus(ERRORS[index], driver.readRomZoneState(0u, enabled));
      TEST_ASSERT_FALSE(enabled);
      const SettingsSnapshot after = driver.snapshot();
      TEST_ASSERT_EQUAL_UINT32(before.totalSuccess, after.totalSuccess);
      TEST_ASSERT_EQUAL_UINT32(before.totalFailures + 1u,
                               after.totalFailures);
      TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ERRORS[index]),
                              static_cast<uint8_t>(after.lastErrorCode));
      TEST_ASSERT_EQUAL_INT32(detail, after.lastErrorDetail);
      TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DriverState::DEGRADED),
                              static_cast<uint8_t>(after.state));
      assertOracleClean(fake);
    }
    {
      ScriptedTransport fake;
      Bus bus;
      bindBus(bus, fake);
      Driver driver;
      initializeDriver(driver, bus, fake, Config{}, CS11_ID);
      const SettingsSnapshot before = driver.snapshot();
      TransferScript failure{};
      failure.expected = romRead(1u);
      failure.result.code = CODES[index];
      failure.result.phase = TransferPhase::START;
      failure.result.detail = detail + 1;
      TEST_ASSERT_TRUE(fake.queueTransfer(failure));
      MutationResult result{MutationEffect::VERIFIED, true};
      assertStatus(ERRORS[index],
                   driver.permanentlyEnableRomZone(1u, result));
      assertMutationResult(result, MutationEffect::NOT_ATTEMPTED, false);
      const SettingsSnapshot after = driver.snapshot();
      TEST_ASSERT_EQUAL_UINT32(before.totalSuccess, after.totalSuccess);
      TEST_ASSERT_EQUAL_UINT32(before.totalFailures + 1u,
                               after.totalFailures);
      TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ERRORS[index]),
                              static_cast<uint8_t>(after.lastErrorCode));
      TEST_ASSERT_EQUAL_INT32(detail + 1, after.lastErrorDetail);
      TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DriverState::DEGRADED),
                              static_cast<uint8_t>(after.state));
      assertOracleClean(fake);
    }
    {
      ScriptedTransport fake;
      Bus bus;
      bindBus(bus, fake);
      Driver driver;
      initializeDriver(driver, bus, fake, Config{}, CS11_ID);
      const SettingsSnapshot before = driver.snapshot();
      TransferScript failure{};
      failure.expected = freezeObservation();
      failure.result.code = CODES[index];
      failure.result.phase = TransferPhase::START;
      failure.result.detail = detail + 2;
      TEST_ASSERT_TRUE(fake.queueTransfer(failure));
      MutationResult result{MutationEffect::VERIFIED, true};
      assertStatus(ERRORS[index],
                   driver.permanentlyFreezeRomZones(result));
      assertMutationResult(result, MutationEffect::NOT_ATTEMPTED, false);
      const SettingsSnapshot after = driver.snapshot();
      TEST_ASSERT_EQUAL_UINT32(before.totalSuccess, after.totalSuccess);
      TEST_ASSERT_EQUAL_UINT32(before.totalFailures + 1u,
                               after.totalFailures);
      TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(ERRORS[index]),
                              static_cast<uint8_t>(after.lastErrorCode));
      TEST_ASSERT_EQUAL_INT32(detail + 2, after.lastErrorDetail);
      TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(DriverState::DEGRADED),
                              static_cast<uint8_t>(after.state));
      assertOracleClean(fake);
    }
  }
}

void test_rom_zone_public_api_nack_matrix_is_exact() {
  static constexpr TransferPhase READ_PHASES[] = {
      TransferPhase::DEVICE_ADDRESS_WRITE,
      TransferPhase::MEMORY_ADDRESS,
      TransferPhase::DEVICE_ADDRESS_READ};
  static constexpr Err READ_ERRORS[] = {
      Err::NACK_DEVICE_ADDRESS, Err::NACK_MEMORY_ADDRESS,
      Err::NACK_DEVICE_ADDRESS};
  for (uint8_t operation = 0u; operation < 2u; ++operation) {
    for (size_t phaseIndex = 0u; phaseIndex < 3u; ++phaseIndex) {
      ScriptedTransport fake;
      Bus bus;
      bindBus(bus, fake);
      Driver driver;
      initializeDriver(driver, bus, fake, Config{}, CS11_ID);
      const SettingsSnapshot before = driver.snapshot();
      TransferScript nack{};
      nack.expected = romRead(0u);
      nack.result.code = TransportCode::NACK;
      nack.result.phase = READ_PHASES[phaseIndex];
      nack.result.firstDeviceAddressAcked = phaseIndex > 0u;
      nack.result.memoryAddressAcked = phaseIndex > 1u;
      TEST_ASSERT_TRUE(fake.queueTransfer(nack));
      Status status{};
      if (operation == 0u) {
        bool enabled = true;
        status = driver.readRomZoneState(0u, enabled);
        TEST_ASSERT_FALSE(enabled);
      } else {
        MutationResult result{MutationEffect::VERIFIED, true};
        status = driver.permanentlyEnableRomZone(0u, result);
        assertMutationResult(result, MutationEffect::NOT_ATTEMPTED, false);
      }
      assertStatus(READ_ERRORS[phaseIndex], status);
      const SettingsSnapshot after = driver.snapshot();
      TEST_ASSERT_EQUAL_UINT32(before.totalSuccess, after.totalSuccess);
      TEST_ASSERT_EQUAL_UINT32(before.totalFailures + 1u,
                               after.totalFailures);
      TEST_ASSERT_EQUAL_UINT8(
          static_cast<uint8_t>(READ_ERRORS[phaseIndex]),
          static_cast<uint8_t>(after.lastErrorCode));
      assertOracleClean(fake);
    }
  }

  static constexpr TransferPhase WRITE_PHASES[] = {
      TransferPhase::DEVICE_ADDRESS_WRITE,
      TransferPhase::MEMORY_ADDRESS,
      TransferPhase::DATA_WRITE};
  static constexpr Err WRITE_ERRORS[] = {
      Err::NACK_DEVICE_ADDRESS, Err::NACK_MEMORY_ADDRESS, Err::NACK_DATA};
  for (size_t phaseIndex = 0u; phaseIndex < 3u; ++phaseIndex) {
    ScriptedTransport fake;
    Bus bus;
    bindBus(bus, fake);
    Driver driver;
    initializeDriver(driver, bus, fake, Config{}, CS11_ID);
    const uint8_t disabled = 0u;
    TEST_ASSERT_TRUE(fake.queueTransfer(withExpected(
        randomReadOk(&disabled, 1u), romRead(0u))));
    TransferScript nack{};
    nack.expected = romMutation(0u);
    nack.result.code = TransportCode::NACK;
    nack.result.phase = WRITE_PHASES[phaseIndex];
    nack.result.firstDeviceAddressAcked = phaseIndex > 0u;
    nack.result.memoryAddressAcked = phaseIndex > 1u;
    TEST_ASSERT_TRUE(fake.queueTransfer(nack));
    const SettingsSnapshot before = driver.snapshot();
    MutationResult result{MutationEffect::VERIFIED, true};
    const Status status = driver.permanentlyEnableRomZone(0u, result);
    assertStatus(WRITE_ERRORS[phaseIndex], status);
    assertMutationResult(result, MutationEffect::NOT_ATTEMPTED, false);
    const SettingsSnapshot after = driver.snapshot();
    TEST_ASSERT_EQUAL_UINT32(before.totalSuccess, after.totalSuccess);
    TEST_ASSERT_EQUAL_UINT32(before.totalFailures + 1u,
                             after.totalFailures);
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(WRITE_ERRORS[phaseIndex]),
        static_cast<uint8_t>(after.lastErrorCode));
    TEST_ASSERT_EQUAL_UINT32(0u, fake.waitCalls);
    assertOracleClean(fake);
  }
}

void test_lock_and_freeze_mutation_nack_phases_are_exact() {
  static constexpr TransferPhase LOCK_PHASES[] = {
      TransferPhase::DEVICE_ADDRESS_WRITE,
      TransferPhase::MEMORY_ADDRESS,
      TransferPhase::DATA_WRITE};
  static constexpr Err LOCK_ERRORS[] = {
      Err::NACK_DEVICE_ADDRESS, Err::NACK_MEMORY_ADDRESS, Err::NACK_DATA};
  for (size_t phaseIndex = 0u; phaseIndex < 3u; ++phaseIndex) {
    ScriptedTransport fake;
    Bus bus;
    bindBus(bus, fake);
    Driver driver;
    initializeDriver(driver, bus, fake, Config{}, CS11_ID);
    TEST_ASSERT_TRUE(fake.queueTransfer(memoryAddressOnlyOk(lockCheck())));
    TransferScript nack{};
    nack.expected = lockMutation();
    nack.result.code = TransportCode::NACK;
    nack.result.phase = LOCK_PHASES[phaseIndex];
    nack.result.firstDeviceAddressAcked = phaseIndex > 0u;
    nack.result.memoryAddressAcked = phaseIndex > 1u;
    TEST_ASSERT_TRUE(fake.queueTransfer(nack));
    const SettingsSnapshot before = driver.snapshot();

    MutationResult result{MutationEffect::VERIFIED, true};
    const Status status = driver.permanentlyLockSecurity(result);

    assertStatus(LOCK_ERRORS[phaseIndex], status);
    assertMutationResult(result, MutationEffect::NOT_ATTEMPTED, false);
    const SettingsSnapshot after = driver.snapshot();
    TEST_ASSERT_EQUAL_UINT32(before.totalSuccess, after.totalSuccess);
    TEST_ASSERT_EQUAL_UINT32(before.totalFailures + 1u,
                             after.totalFailures);
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(LOCK_ERRORS[phaseIndex]),
        static_cast<uint8_t>(after.lastErrorCode));
    TEST_ASSERT_EQUAL_UINT32(0u, fake.waitCalls);
    assertOracleClean(fake);
  }

  static constexpr TransferPhase FREEZE_PHASES[] = {
      TransferPhase::MEMORY_ADDRESS,
      TransferPhase::DATA_WRITE};
  static constexpr Err FREEZE_ERRORS[] = {
      Err::NACK_MEMORY_ADDRESS, Err::NACK_DATA};
  for (size_t phaseIndex = 0u; phaseIndex < 2u; ++phaseIndex) {
    ScriptedTransport fake;
    Bus bus;
    bindBus(bus, fake);
    Driver driver;
    initializeDriver(driver, bus, fake, Config{}, CS11_ID);
    TEST_ASSERT_TRUE(fake.queueTransfer(withExpected(
        addressOnlyOk(), freezeObservation())));
    TransferScript nack{};
    nack.expected = freezeMutation();
    nack.result.code = TransportCode::NACK;
    nack.result.phase = FREEZE_PHASES[phaseIndex];
    nack.result.firstDeviceAddressAcked = true;
    nack.result.memoryAddressAcked = phaseIndex > 0u;
    TEST_ASSERT_TRUE(fake.queueTransfer(nack));
    const SettingsSnapshot before = driver.snapshot();

    MutationResult result{MutationEffect::VERIFIED, true};
    const Status status = driver.permanentlyFreezeRomZones(result);

    assertStatus(FREEZE_ERRORS[phaseIndex], status);
    assertMutationResult(result, MutationEffect::NOT_ATTEMPTED, false);
    const SettingsSnapshot after = driver.snapshot();
    TEST_ASSERT_EQUAL_UINT32(before.totalSuccess, after.totalSuccess);
    TEST_ASSERT_EQUAL_UINT32(before.totalFailures + 1u,
                             after.totalFailures);
    TEST_ASSERT_EQUAL_UINT8(
        static_cast<uint8_t>(FREEZE_ERRORS[phaseIndex]),
        static_cast<uint8_t>(after.lastErrorCode));
    TEST_ASSERT_EQUAL_UINT32(0u, fake.waitCalls);
    assertOracleClean(fake);
  }
}
