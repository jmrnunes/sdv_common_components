#include "frame.hpp"

namespace sdv::link {

namespace {

constexpr size_t kOffVersion = 0;
constexpr size_t kOffUnit = 1;
constexpr size_t kOffChannel = 2;
constexpr size_t kOffType = 3;
constexpr size_t kOffLength = 4;
constexpr size_t kOffCounter = 5;
constexpr size_t kOffTimestamp = 9;
constexpr size_t kOffTestTag = 13;
static_assert(kOffTestTag + 2 == kHeaderSize, "header layout");

}  // namespace

void putLe16(uint8_t* out, uint16_t value)
{
    out[0] = static_cast<uint8_t>(value & 0xFFU);
    out[1] = static_cast<uint8_t>(value >> 8);
}

void putLe32(uint8_t* out, uint32_t value)
{
    for (size_t i = 0; i < 4; ++i) {
        out[i] = static_cast<uint8_t>((value >> (8 * i)) & 0xFFU);
    }
}

uint16_t getLe16(const uint8_t* in)
{
    return static_cast<uint16_t>(in[0] | (in[1] << 8));
}

uint32_t getLe32(const uint8_t* in)
{
    uint32_t value = 0;
    for (size_t i = 0; i < 4; ++i) {
        value |= static_cast<uint32_t>(in[i]) << (8 * i);
    }
    return value;
}

const char* statusName(DecodeStatus status)
{
    switch (status) {
    case DecodeStatus::Ok: return "ok";
    case DecodeStatus::TooShort: return "too short";
    case DecodeStatus::TooLong: return "too long";
    case DecodeStatus::BadEncoding: return "bad encoding";
    case DecodeStatus::BadLength: return "bad length";
    case DecodeStatus::BadCrc: return "bad crc";
    case DecodeStatus::BadVersion: return "bad version";
    case DecodeStatus::BadChannel: return "bad channel";
    }
    return "unknown";
}

uint16_t crc16(const uint8_t* data, size_t size)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < size; ++i) {
        crc = static_cast<uint16_t>(crc ^ (static_cast<uint16_t>(data[i]) << 8));
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t shifted = static_cast<uint32_t>(crc) << 1;  // 32 bits so no signed arithmetic is involved; the cast keeps the low 16
            crc = (crc & 0x8000U) != 0 ? static_cast<uint16_t>(shifted ^ 0x1021U) : static_cast<uint16_t>(shifted);
        }
    }
    return crc;
}

size_t encodeRaw(const Frame& frame, uint8_t* out, size_t capacity)
{
    if (frame.length > kMaxPayload) {
        return 0;
    }
    const size_t total = kHeaderSize + frame.length + kCrcSize;
    if (capacity < total) {
        return 0;
    }
    out[kOffVersion] = kVersion;
    out[kOffUnit] = frame.unit;
    out[kOffChannel] = static_cast<uint8_t>(frame.channel);
    out[kOffType] = frame.type;
    out[kOffLength] = frame.length;
    putLe32(out + kOffCounter, frame.counter);
    putLe32(out + kOffTimestamp, frame.timestampMs);
    putLe16(out + kOffTestTag, frame.testTag);
    for (size_t i = 0; i < frame.length; ++i) {
        out[kHeaderSize + i] = frame.payload[i];
    }
    putLe16(out + kHeaderSize + frame.length, crc16(out, kHeaderSize + frame.length));
    return total;
}

DecodeStatus decodeRaw(const uint8_t* uncheckedIn, size_t uncheckedSize, Frame& out)
{
    if (uncheckedSize < kHeaderSize + kCrcSize) {
        return DecodeStatus::TooShort;
    }
    const uint8_t length = uncheckedIn[kOffLength];
    if (length > kMaxPayload || uncheckedSize != kHeaderSize + length + kCrcSize) {
        return DecodeStatus::BadLength;
    }
    if (getLe16(uncheckedIn + kHeaderSize + length) != crc16(uncheckedIn, kHeaderSize + length)) {
        return DecodeStatus::BadCrc;
    }
    if (uncheckedIn[kOffVersion] != kVersion) {
        return DecodeStatus::BadVersion;
    }
    if (uncheckedIn[kOffChannel] > static_cast<uint8_t>(Channel::Test)) {
        return DecodeStatus::BadChannel;
    }
    Frame frame;
    frame.unit = uncheckedIn[kOffUnit];
    frame.channel = static_cast<Channel>(uncheckedIn[kOffChannel]);
    frame.type = uncheckedIn[kOffType];
    frame.length = length;
    frame.counter = getLe32(uncheckedIn + kOffCounter);
    frame.timestampMs = getLe32(uncheckedIn + kOffTimestamp);
    frame.testTag = getLe16(uncheckedIn + kOffTestTag);
    for (size_t i = 0; i < length; ++i) {
        frame.payload[i] = uncheckedIn[kHeaderSize + i];
    }
    out = frame;
    return DecodeStatus::Ok;
}

size_t cobsEncode(const uint8_t* in, size_t size, uint8_t* out, size_t capacity)
{
    if (size == 0 || size > 254 || capacity < size + 1) {
        return 0;
    }
    size_t codePos = 0;  // where the length code of the block being filled goes
    size_t w = 1;
    uint8_t code = 1;
    for (size_t i = 0; i < size; ++i) {
        if (in[i] == 0) {
            out[codePos] = code;
            codePos = w++;
            code = 1;
        } else {
            out[w++] = in[i];
            ++code;
        }
    }
    out[codePos] = code;
    return w;
}

size_t cobsDecode(const uint8_t* uncheckedIn, size_t uncheckedSize, uint8_t* out, size_t capacity)
{
    size_t r = 0;
    size_t w = 0;
    while (r < uncheckedSize) {
        const uint8_t code = uncheckedIn[r++];
        if (code == 0) {
            return 0;
        }
        const size_t n = static_cast<size_t>(code) - 1;
        if (r + n > uncheckedSize || w + n > capacity) {
            return 0;
        }
        for (size_t i = 0; i < n; ++i) {
            if (uncheckedIn[r + i] == 0) {
                return 0;
            }
            out[w++] = uncheckedIn[r + i];
        }
        r += n;
        if (code != 0xFF && r < uncheckedSize) {  // a block that is not full stood for a zero byte
            if (w >= capacity) {
                return 0;
            }
            out[w++] = 0;
        }
    }
    return w;
}

size_t wrapWire(const uint8_t* raw, size_t rawSize, uint8_t* out, size_t capacity)
{
    if (rawSize > kMaxRawSize) {
        return 0;
    }
    const size_t stuffed = cobsEncode(raw, rawSize, out, capacity);
    if (stuffed == 0 || stuffed >= capacity) {
        return 0;
    }
    out[stuffed] = 0;
    return stuffed + 1;
}

size_t encodeWire(const Frame& frame, uint8_t* out, size_t capacity)
{
    std::array<uint8_t, kMaxRawSize> raw{};
    const size_t rawSize = encodeRaw(frame, raw.data(), raw.size());
    return rawSize == 0 ? 0 : wrapWire(raw.data(), rawSize, out, capacity);
}

FeedResult StreamDecoder::feed(uint8_t uncheckedByte, Frame& out)
{
    if (uncheckedByte != 0) {
        if (used_ < buffer_.size()) {
            buffer_[used_++] = uncheckedByte;
        } else {
            overflow_ = true;
        }
        return FeedResult::Pending;
    }
    const size_t used = used_;
    const bool overflow = overflow_;
    used_ = 0;
    overflow_ = false;
    if (used == 0 && !overflow) {
        return FeedResult::Pending;  // two delimiters in a row carry nothing
    }
    if (overflow) {
        lastRejection_ = DecodeStatus::TooLong;
        return FeedResult::Rejected;
    }
    std::array<uint8_t, kMaxRawSize + 1> raw{};
    const size_t rawSize = cobsDecode(buffer_.data(), used, raw.data(), raw.size());
    if (rawSize == 0) {
        lastRejection_ = DecodeStatus::BadEncoding;
        return FeedResult::Rejected;
    }
    const DecodeStatus status = decodeRaw(raw.data(), rawSize, out);
    if (status != DecodeStatus::Ok) {
        lastRejection_ = status;
        return FeedResult::Rejected;
    }
    return FeedResult::Frame;
}

}  // namespace sdv::link
