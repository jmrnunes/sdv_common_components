/* The frame that every message between the vehicle, the remote, the gateway board and the safety core carries
 * (docs/architecture/link_frame.md; C++17, no operating system, no heap, no exceptions, so it builds for the ESP32 and for QNX alike).
 *
 * A frame is built in three steps, each a function here:
 *   Frame  --encodeRaw-->  raw bytes (header, payload, CRC-16)  --cobsEncode-->  no zero byte left  --+ a zero delimiter-->  on the wire
 * and the receiver undoes them in the opposite order; StreamDecoder does all of that on a byte stream and says why it rejected a frame.
 * The receiver trusts nothing: the safety core runs these checks itself, the gateway board is only a relay (docs/architecture/vehicle_api.md).
 * Names: a parameter that starts with "unchecked" holds bytes that have not passed the checks; units are in names (docs/architecture/naming_convention.md). */
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace sdv::link {

constexpr uint8_t kVersion = 1;
constexpr size_t kHeaderSize = 15;  // version, unit, channel, type, length, counter (4), timestamp (4), test tag (2)
constexpr size_t kCrcSize = 2;
constexpr size_t kMaxPayload = 48;
constexpr size_t kMaxRawSize = kHeaderSize + kMaxPayload + kCrcSize;  // 65
constexpr size_t kMaxWireSize = kMaxRawSize + 2;                      // COBS adds one byte, then the delimiter

/* Data goes to the safety core; Test is for the development build's fault agent and is dropped by the link driver in production. */
enum class Channel : uint8_t { Data = 0, Test = 1 };

struct Frame {
    uint8_t unit = 0;  // which vehicle or remote sent it (the receiver obeys only the unit it is paired with)
    Channel channel = Channel::Data;
    uint8_t type = 0;  // what the payload means (the signal tables, a later step)
    uint32_t counter = 0;      // per sender, +1 for every frame; the receiver detects repeats, gaps and a restart with it
    uint32_t timestampMs = 0;  // sender's milliseconds since it started: ordering, age and lining up logs, never a timeout
    uint16_t testTag = 0;      // the injection active at the sender, zero outside a test; the core only logs it (A-039)
    uint8_t length = 0;        // payload bytes in use, at most kMaxPayload
    std::array<uint8_t, kMaxPayload> payload{};
};

/* Why a frame was refused; the auditor counts these. Ok is the only status that fills the Frame. */
enum class DecodeStatus : uint8_t { Ok, TooShort, TooLong, BadEncoding, BadLength, BadCrc, BadVersion, BadChannel };
const char* statusName(DecodeStatus status);

/* Little-endian helpers for payloads (the same ones the header uses), so a payload is also written byte by byte. */
void putLe16(uint8_t* out, uint16_t value);
void putLe32(uint8_t* out, uint32_t value);
uint16_t getLe16(const uint8_t* in);
uint32_t getLe32(const uint8_t* in);

/* CRC-16/CCITT-FALSE: polynomial 0x1021, start value 0xFFFF, no reflection, no final xor (check value of "123456789" is 0x29B1). */
uint16_t crc16(const uint8_t* data, size_t size);

/* Raw frame: all fields little-endian, written byte by byte (no structure overlay, so no padding or byte-order surprises).
 * Returns the number of bytes written, or 0 if the payload is too long or the capacity too small. */
size_t encodeRaw(const Frame& frame, uint8_t* out, size_t capacity);
/* Checks a raw frame in this order: size, length field, CRC, version, channel. A corrupted frame therefore reports BadCrc, not a field. */
DecodeStatus decodeRaw(const uint8_t* uncheckedIn, size_t uncheckedSize, Frame& out);

/* Consistent Overhead Byte Stuffing for 1 to 254 bytes (one byte of overhead, no zero byte in the output). Returns the output size, or 0 on an error:
 * empty or too long input, too small a capacity; when decoding also a zero inside the data or a length code that runs past the end. */
size_t cobsEncode(const uint8_t* in, size_t size, uint8_t* out, size_t capacity);
size_t cobsDecode(const uint8_t* uncheckedIn, size_t uncheckedSize, uint8_t* out, size_t capacity);

/* Raw frame -> bytes for the wire (COBS and the zero delimiter), for a relay that forwards a frame it did not build and does not look inside.
 * Returns 0 if the size is 0 or over kMaxRawSize, or the capacity is too small (kMaxWireSize is always enough). */
size_t wrapWire(const uint8_t* raw, size_t rawSize, uint8_t* out, size_t capacity);
/* Frame -> bytes for the wire, ending with the zero delimiter. Returns 0 if it does not fit. */
size_t encodeWire(const Frame& frame, uint8_t* out, size_t capacity);

enum class FeedResult : uint8_t { Pending, Frame, Rejected };

/* Receiving side: feed it every byte as it arrives. A lost or flipped byte costs the frame it is in and nothing more, because the next zero
 * delimiter starts a fresh frame. Fixed buffer; garbage without a delimiter cannot overflow it. */
class StreamDecoder {
public:
    FeedResult feed(uint8_t uncheckedByte, Frame& out);
    DecodeStatus lastRejection() const { return lastRejection_; }

private:
    std::array<uint8_t, kMaxWireSize> buffer_{};
    size_t used_ = 0;
    bool overflow_ = false;
    DecodeStatus lastRejection_ = DecodeStatus::Ok;
};

}  // namespace sdv::link
