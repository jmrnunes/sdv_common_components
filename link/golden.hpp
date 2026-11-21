/* One fixed frame and its exact bytes, produced by an independent implementation (Python binascii.crc_hqx and a textbook COBS). The laptop test
 * and the ESP32 firmware both check against these, so a change of compiler, chip or byte order that alters the format is caught where it happens. */
#pragma once

#include <array>
#include <cstdint>

#include "frame.hpp"

namespace sdv::link::golden {

inline constexpr std::array<uint8_t, 21> kRaw = {0x01, 0x02, 0x00, 0x03, 0x04, 0x04, 0x03, 0x02, 0x01, 0x0D, 0x0C,
                                                 0x0B, 0x0A, 0x06, 0x05, 0x00, 0x11, 0x22, 0x00, 0xCA, 0xA0};
inline constexpr std::array<uint8_t, 23> kWire = {0x03, 0x01, 0x02, 0x0D, 0x03, 0x04, 0x04, 0x03, 0x02, 0x01, 0x0D, 0x0C,
                                                  0x0B, 0x0A, 0x06, 0x05, 0x03, 0x11, 0x22, 0x03, 0xCA, 0xA0, 0x00};

Frame frame();

/* True if this build encodes the golden frame to exactly kRaw and kWire, and decodes both back to it, including through the stream decoder. */
bool check();

}  // namespace sdv::link::golden
