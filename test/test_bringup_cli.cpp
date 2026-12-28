#include <unity.h>

#include <cstddef>
#include <cstdint>
#include <string>

#include "BringupCli.h"
#include "support/CliWireScript.h"
#include "support/TestAccess.h"

namespace {

using namespace at21cs_example;
using AT21CS::test::RecordingOutput;
using AT21CS::test::TestAccess;
using AT21CS::test::queueCliManufacturer;
using AT21CS::test::queueCliNack;
using AT21CS::test::queueCliStartup;

// Literal bytes emitted by the original Arduino example, including its mix of
// println (CRLF) and printf (LF) line endings.
constexpr char HELP[] =
    "Commands:\r\n"
    "  help\n"
    "  status\n"
    "  presence\n"
    "  probe\n"
    "  manufacturer\n"
    "  serial\n"
    "  read-eeprom <address> <length>\n"
    "  read-security <address> <length>\n"
    "  security-locked\n"
    "  rom-zone <0..3>\n"
    "  speed <high|standard>\n"
    "  recover\n"
    "  write-page <address> <2..16 hexadecimal digits> CONFIRM_EEPROM_OVERWRITE\n"
    "  shutdown\n";

const char* input = "";

int readChar() {
  return *input == '\0' ? -1 : static_cast<unsigned char>(*input++);
}

uint32_t nowMs() { return 200; }

struct Console {
  RecordingOutput output;
  WireInstance wire;
  BringupCli cli{wire, output, nowMs, readChar};

  void startWithDevice() {
    TEST_ASSERT_TRUE(queueCliStartup(wire.backend));
    cli.start();
    TEST_ASSERT_TRUE(wire.driver.isInitialized());
  }

  void command(const char* text) {
    input = text;
    output.bytes.clear();
    cli.pollInput();
    cli.step();
  }
};

void expectBytes(const std::string& expected, const RecordingOutput& output,
                 const char* context = "") {
  TEST_ASSERT_EQUAL_size_t_MESSAGE(expected.size(), output.bytes.size(), context);
  TEST_ASSERT_EQUAL_MEMORY_MESSAGE(expected.data(), output.bytes.data(),
                                   expected.size(), context);
}

void checkManualProbeFailure(AT21CS::DriverState expectedState) {
  Console console;
  console.startWithDevice();
  auto& wire = console.wire;
  const AT21CS::SerialNumberInfo serial{{0xA0, 1, 2, 3, 4, 5, 6, 0xF8}, true, true};
  (void)wire.policy().noteSerial(AT21CS::Status::Ok(), serial);
  TEST_ASSERT_TRUE(queueCliManufacturer(wire.backend, 0x00D380U));
  const ServiceResult poll = wire.serviceHotPlug(
      100, board::DETECT_SAMPLE_MS, board::DETECT_DEBOUNCE_MS, board::HOTPLUG_POLL_MS);
  TEST_ASSERT_TRUE(poll.action == AutomaticAction::PROBE && poll.status.ok());
  TEST_ASSERT_TRUE(wire.policy().identityCurrent());

  const bool nack = expectedState == AT21CS::DriverState::OFFLINE;
  TEST_ASSERT_TRUE(nack ? queueCliNack(wire.backend)
                        : queueCliManufacturer(wire.backend, 0x00D200U));
  const uint16_t before = TestAccess::timingLockAcquireCount(wire.backend);
  console.command("probe\n");
  expectBytes(nack ? "probe: NACK_DEVICE_ADDRESS detail=589824 phase=DEVICE_ADDRESS_READ "
                     "index=0 msg=NACK_DEVICE_ADDRESS\n"
                   : "probe: PART_MISMATCH detail=53760 phase=NONE index=53760 msg=PART_MISMATCH\n",
              console.output);
  TEST_ASSERT_TRUE(wire.driver.state() == expectedState);
  console.command("status\n");
  TEST_ASSERT_EQUAL_UINT16(before + 1U, TestAccess::timingLockAcquireCount(wire.backend));
  TEST_ASSERT_FALSE(TestAccess::testOverflow(wire.backend));
  const std::string& status = console.output.bytes;
  TEST_ASSERT_TRUE(status.find(nack ? "state=OFFLINE " : "state=FAULT ") != std::string::npos);
  TEST_ASSERT_TRUE(status.find("[A] identity-known=yes current=no presence=disabled\r\n") !=
                   std::string::npos);
  TEST_ASSERT_TRUE(status.find("[A] last-automatic=probe status=OK detail=0\n") !=
                   std::string::npos);
  TEST_ASSERT_EQUAL_UINT8_ARRAY(serial.bytes, wire.policy().identity(), sizeof(serial.bytes));
}

}  // namespace

void test_bringup_help_dispatch_and_confirmation_output() {
  Console console;
  console.command("help\r\n");
  expectBytes(HELP, console.output);
  // Consume the LF left after the CR completed the command.
  console.cli.pollInput();
  console.cli.step();
  expectBytes(HELP, console.output);

  struct Case { const char* command; const char* reply; };
  const Case cases[] = {
      {"missing\n", "unknown command; use help\r\n"},
      {"read-eeprom 0\n", "usage: read-eeprom <address> <length>\n"},
      {"write-page 0 AA\n",
       "usage: write-page <address> <2..16 hexadecimal digits> CONFIRM_EEPROM_OVERWRITE\n"},
      {"write-page 0 AA confirm\n",
       "write rejected; final token must be exactly CONFIRM_EEPROM_OVERWRITE\n"},
      {"a b c d e f g h i\n", "input rejected: too many arguments\r\n"},
      {"presence\n", "presence: inactive\r\n"},
  };
  for (const Case& item : cases) {
    console.command(item.command);
    expectBytes(item.reply, console.output, item.command);
  }
}

void test_bringup_poll_budget_and_overlong_line_recovery() {
  Console console;
  const std::string text = std::string(LINE_BYTES, 'a') + "\nhelp\n";
  input = text.c_str();
  console.cli.pollInput();
  TEST_ASSERT_EQUAL_STRING("\nhelp\n", input);
  TEST_ASSERT_TRUE(console.output.bytes.empty());
  console.cli.pollInput();
  expectBytes("input rejected: line too long\r\n", console.output);
  console.output.bytes.clear();
  console.cli.pollInput();
  console.cli.step();
  expectBytes(HELP, console.output);
}

void test_bringup_invalid_arguments_are_rejected_before_wire_activity() {
  Console console;
  auto& backend = console.wire.backend;
  console.startWithDevice();
  // Isolate command traffic from the independently scheduled hot-plug work.
  console.wire.policy().stop();
  const uint16_t before = TestAccess::lineEventCount(backend);

  constexpr char eeprom[] = "invalid EEPROM range; use address 0..127 and length 1..32\r\n";
  constexpr char security[] = "invalid Security range; use address 0..31 and length 1..32\r\n";
  constexpr char page[] = "invalid page write: use one page, 1..8 bytes, exact hex\r\n";
  struct Case { const char* command; const char* reply; };
  const Case cases[] = {
      {"read-eeprom 128 1\n", eeprom}, {"read-eeprom 0 0\n", eeprom},
      {"read-eeprom bad 1\n", eeprom}, {"read-eeprom 127 2\n", eeprom},
      {"read-eeprom 0 33\n", eeprom}, {"read-eeprom 0 0x1\n", eeprom},
      {"read-security 32 1\n", security}, {"read-security 0 0\n", security},
      {"read-security 31 2\n", security}, {"read-security 0 33\n", security},
      {"rom-zone 4\n", "invalid ROM zone; use 0..3\r\n"},
      {"speed fastest\n", "invalid speed; use high or standard\r\n"},
      {"write-page 128 AA CONFIRM_EEPROM_OVERWRITE\n", page},
      {"write-page 0 ABC CONFIRM_EEPROM_OVERWRITE\n", page},
      {"write-page 0 GG CONFIRM_EEPROM_OVERWRITE\n", page},
      {"write-page 0 001122334455667788 CONFIRM_EEPROM_OVERWRITE\n", page},
      {"write-page 7 AABB CONFIRM_EEPROM_OVERWRITE\n", page},
      {"write-page 127 AABB CONFIRM_EEPROM_OVERWRITE\n", page},
      {"write-page 0 AA wrong\n",
       "write rejected; final token must be exactly CONFIRM_EEPROM_OVERWRITE\n"},
  };
  for (const Case& item : cases) {
    console.command(item.command);
    expectBytes(item.reply, console.output, item.command);
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(before, TestAccess::lineEventCount(backend),
                                     item.command);
  }
}

void test_bringup_manufacturer_reports_returned_id_without_changing_cache() {
  struct Case { uint32_t id; const char* labels; };
  const Case cases[] = {
      {0x00D380U, "raw=0x00D380 part=AT21CS11 revision=0\n"},
      {0x00D200U, "raw=0x00D200 part=AT21CS01 revision=0\n"},
      {0x00D385U, "raw=0x00D385 part=AT21CS11 revision=5\n"},
      {0xFFFFFFU, "raw=0xFFFFFF part=UNKNOWN revision=7\n"},
      {0, nullptr},  // Address NACK, no payload.
  };
  for (const Case& item : cases) {
    Console console;
    console.startWithDevice();
    auto& backend = console.wire.backend;
    const uint16_t before = TestAccess::timingLockAcquireCount(backend);
    TEST_ASSERT_TRUE(item.labels ? queueCliManufacturer(backend, item.id)
                                 : queueCliNack(backend));
    console.command("manufacturer\n");
    TEST_ASSERT_EQUAL_UINT16(before + 1U, TestAccess::timingLockAcquireCount(backend));
    TEST_ASSERT_FALSE(TestAccess::testOverflow(backend));
    const auto& driver = console.wire.driver;
    TEST_ASSERT_EQUAL_HEX32(0x00D380U, driver.manufacturerId());
    TEST_ASSERT_TRUE(driver.detectedPart() == AT21CS::PartType::AT21CS11);
    TEST_ASSERT_EQUAL_UINT8(0, driver.siliconRevision());
    if (item.labels) {
      expectBytes(std::string("manufacturer: OK detail=0 phase=NONE index=0 msg=OK\n") +
                      item.labels, console.output, item.labels);
    } else {
      expectBytes("manufacturer: NACK_DEVICE_ADDRESS detail=589824 phase=DEVICE_ADDRESS_READ "
                  "index=0 msg=NACK_DEVICE_ADDRESS\n", console.output);
    }
  }
}

void test_bringup_manual_probe_nack_invalidates_serial() {
  checkManualProbeFailure(AT21CS::DriverState::OFFLINE);
}

void test_bringup_manual_probe_part_mismatch_invalidates_serial() {
  checkManualProbeFailure(AT21CS::DriverState::FAULT);
}

void test_bringup_absent_startup_presence_and_shutdown_output() {
  Console console;
  console.cli.start();
  expectBytes(std::string("startup: NOT_PRESENT detail=0 phase=NONE index=0 msg=NOT_PRESENT\n"
                          "device absent; binding retained for recover\r\n") + HELP,
              console.output);
  TEST_ASSERT_TRUE(console.wire.driver.isBound());
  console.command("presence\n");
  expectBytes("presence: disabled\r\n", console.output);
  console.command("shutdown\n");
  // Automatic work gets its turn while the second command remains pending.
  expectBytes("[A automatic recover] NOT_PRESENT detail=0\n", console.output);
  console.output.bytes.clear();
  console.cli.step();
  expectBytes("shutdown: OK detail=0 phase=NONE index=0 msg=OK\n", console.output);
  TEST_ASSERT_TRUE(console.wire.backend.isInitialized());
  console.output.bytes.clear();
  console.cli.step();
  expectBytes("shutdown: backend released\r\n", console.output);
  TEST_ASSERT_FALSE(console.wire.backend.isInitialized());
}

void test_multi_wire_status_output_preserves_byte_and_number_formats() {
  Console console;
  console.cli.start();
  console.cli.step();
  console.output.bytes.clear();
  // The multi-device example uses the shared formatter for either wire.
  printInstanceStatus(console.output, "B", console.wire);
  expectBytes("[B] active=yes bus=bound driver=bound initialized=no state=OFFLINE "
              "address=0 failures=2 automatic-blocked=no recovery-pending=yes\n"
              "[B] expected=AT21CS11 detected=UNKNOWN manufacturer=0x000000 revision=0 "
              "speed=HIGH_SPEED known=no generation=2\n"
              "[B] identity-known=no current=no presence=disabled\r\n"
              "[B] last-automatic=recover status=NOT_PRESENT detail=0\n", console.output);
  console.output.bytes.clear();
  TestAccess::seedGeneration(console.wire.bus, UINT64_C(4294967303));
  printInstanceStatus(console.output, "B", console.wire);
  TEST_ASSERT_TRUE(console.output.bytes.find("generation=4294967303\n") != std::string::npos);
  console.output.bytes.clear();
  const uint8_t data[] = {0x00, 0x0A, 0xFF};
  printBytes(console.output, data, sizeof(data));
  expectBytes("00 0A FF\r\n", console.output);
}

void test_cli_output_accepts_exact_fit_and_reports_truncation() {
  RecordingOutput output;
  const std::string exact(CliOutput::FORMAT_BYTES - 1, 'x');
  TEST_ASSERT_TRUE(output.printf("%s", exact.c_str()));
  expectBytes(exact, output);
  output.bytes.clear();
  TEST_ASSERT_FALSE(output.printf("%s!", exact.c_str()));
  expectBytes("output truncated\r\n", output);
}
