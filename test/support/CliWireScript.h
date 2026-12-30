#pragma once

#include <string>

#include "CliOutput.h"
#include "TestAccess.h"

namespace AT21CS::test {

class RecordingOutput : public at21cs_example::CliOutput {
 public:
  void write(const char* data, size_t length) override {
    bytes.append(data, length);
  }

  std::string bytes;
};

// Script the samples consumed by a direct read: idle high, address ACK,
// 24 data bits (MSb first) and the released line at Stop.
inline bool queueCliManufacturer(Esp32Transport& backend, uint32_t id) {
  if (!TestAccess::queueLineLevel(backend, true) ||
      !TestAccess::queueLineLevel(backend, false)) {
    return false;
  }
  for (uint32_t bit = 1U << 23; bit != 0; bit >>= 1) {
    if (!TestAccess::queueLineLevel(backend, (id & bit) != 0)) {
      return false;
    }
  }
  return TestAccess::queueLineLevel(backend, true);
}

inline bool queueCliStartup(Esp32Transport& backend, uint32_t id = 0x00D380U) {
  // Discovery response, release and idle before identification.
  return TestAccess::queueLineLevel(backend, false) &&
         TestAccess::queueLineLevel(backend, true) &&
         TestAccess::queueLineLevel(backend, true) &&
         queueCliManufacturer(backend, id);
}

inline bool queueCliNack(Esp32Transport& backend) {
  // Idle, address NACK and Stop all sample high.
  return TestAccess::queueLineLevel(backend, true) &&
         TestAccess::queueLineLevel(backend, true) &&
         TestAccess::queueLineLevel(backend, true);
}

}  // namespace AT21CS::test
