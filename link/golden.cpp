#include "golden.hpp"

namespace sdv::link::golden {

namespace {

bool sameFrame(const Frame& a, const Frame& b)
{
    if (a.unit != b.unit || a.channel != b.channel || a.type != b.type || a.counter != b.counter || a.timestampMs != b.timestampMs ||
        a.testTag != b.testTag || a.length != b.length) {
        return false;
    }
    for (size_t i = 0; i < a.length; ++i) {
        if (a.payload[i] != b.payload[i]) {
            return false;
        }
    }
    return true;
}

}  // namespace

Frame frame()
{
    Frame f;
    f.unit = 2;
    f.channel = Channel::Data;
    f.type = 3;
    f.counter = 0x01020304U;
    f.timestampMs = 0x0A0B0C0DU;
    f.testTag = 0x0506;
    f.length = 4;
    f.payload[0] = 0x00;
    f.payload[1] = 0x11;
    f.payload[2] = 0x22;
    f.payload[3] = 0x00;
    return f;
}

bool check()
{
    const Frame expected = frame();
    std::array<uint8_t, kMaxRawSize> raw{};
    const size_t rawSize = encodeRaw(expected, raw.data(), raw.size());
    if (rawSize != kRaw.size()) {
        return false;
    }
    for (size_t i = 0; i < rawSize; ++i) {
        if (raw[i] != kRaw[i]) {
            return false;
        }
    }
    std::array<uint8_t, kMaxWireSize> wire{};
    const size_t wireSize = encodeWire(expected, wire.data(), wire.size());
    if (wireSize != kWire.size()) {
        return false;
    }
    for (size_t i = 0; i < wireSize; ++i) {
        if (wire[i] != kWire[i]) {
            return false;
        }
    }
    Frame decoded;
    if (decodeRaw(kRaw.data(), kRaw.size(), decoded) != DecodeStatus::Ok || !sameFrame(decoded, expected)) {
        return false;
    }
    StreamDecoder stream;
    Frame fromStream;
    FeedResult last = FeedResult::Pending;
    for (uint8_t byte : kWire) {
        last = stream.feed(byte, fromStream);
    }
    return last == FeedResult::Frame && sameFrame(fromStream, expected);
}

}  // namespace sdv::link::golden
