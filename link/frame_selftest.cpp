/* Native test of the frame code (docs/architecture/link_frame.md). Prints PASS or FAIL for each check and exits 1 on any failure.
 * The golden bytes were produced by an independent implementation (Python: binascii.crc_hqx for the CRC and a textbook COBS), so the test
 * checks the format as written down and not only that the code agrees with itself. The ESP32 firmware runs the same vectors. */
#include <array>
#include <cstdint>
#include <iostream>
#include <vector>

#include "frame.hpp"
#include "golden.hpp"

using namespace sdv::link;

namespace {

int failures = 0;

void check(bool ok, const char* what)
{
    std::cout << (ok ? "PASS  " : "FAIL  ") << what << '\n';
    if (!ok) {
        ++failures;
    }
}

Frame goldenFrame()
{
    return golden::frame();
}

const std::vector<uint8_t> kGoldenRaw(golden::kRaw.begin(), golden::kRaw.end());
const std::vector<uint8_t> kGoldenWire(golden::kWire.begin(), golden::kWire.end());

bool same(const Frame& a, const Frame& b)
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

Frame varied(uint32_t seed)
{
    Frame f;
    f.unit = static_cast<uint8_t>(seed * 7U);
    f.channel = (seed % 5U == 0U) ? Channel::Test : Channel::Data;
    f.type = static_cast<uint8_t>(seed * 13U);
    f.counter = seed * 2654435761U;
    f.timestampMs = seed * 40503U;
    f.testTag = static_cast<uint16_t>(seed * 31U);
    f.length = static_cast<uint8_t>(seed % (kMaxPayload + 1));
    for (size_t i = 0; i < f.length; ++i) {
        f.payload[i] = static_cast<uint8_t>((seed + i) % 3U == 0U ? 0U : seed * 17U + i * 29U);  // many zeros on purpose
    }
    return f;
}

/* Feeds all bytes; returns how many frames came out and keeps the last one. */
size_t feedAll(StreamDecoder& d, const std::vector<uint8_t>& bytes, Frame& last, size_t* rejected)
{
    size_t frames = 0;
    for (uint8_t b : bytes) {
        Frame f;
        const FeedResult r = d.feed(b, f);
        if (r == FeedResult::Frame) {
            ++frames;
            last = f;
        } else if (r == FeedResult::Rejected && rejected != nullptr) {
            ++*rejected;
        }
    }
    return frames;
}

std::vector<uint8_t> wireOf(const Frame& f)
{
    std::array<uint8_t, kMaxWireSize> w{};
    const size_t n = encodeWire(f, w.data(), w.size());
    return std::vector<uint8_t>(w.begin(), w.begin() + static_cast<std::ptrdiff_t>(n));
}

}  // namespace

int main()
{
    const std::array<uint8_t, 9> text = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    check(crc16(text.data(), text.size()) == 0x29B1, "CRC-16/CCITT-FALSE of \"123456789\" is 0x29B1");

    std::array<uint8_t, kMaxRawSize> raw{};
    const size_t rawSize = encodeRaw(goldenFrame(), raw.data(), raw.size());
    check(rawSize == kGoldenRaw.size() && std::vector<uint8_t>(raw.begin(), raw.begin() + static_cast<std::ptrdiff_t>(rawSize)) == kGoldenRaw,
          "raw bytes equal the independently produced golden bytes");
    check(wireOf(goldenFrame()) == kGoldenWire, "wire bytes (COBS and delimiter) equal the golden bytes");

    check(golden::check(), "golden::check(), the routine the firmware runs at start, passes");
    {
        std::array<uint8_t, 4> le{};
        putLe32(le.data(), 0x01020304U);
        check(le[0] == 0x04 && le[3] == 0x01 && getLe32(le.data()) == 0x01020304U, "putLe32 and getLe32 are little-endian and agree");
        putLe16(le.data(), 0xA1B2);
        check(le[0] == 0xB2 && le[1] == 0xA1 && getLe16(le.data()) == 0xA1B2, "putLe16 and getLe16 are little-endian and agree");
        std::array<uint8_t, kMaxWireSize> w{};
        check(wrapWire(golden::kRaw.data(), golden::kRaw.size(), w.data(), w.size()) == golden::kWire.size() && w[22] == 0,
              "wrapWire turns the golden raw frame into the golden wire frame");
        check(wrapWire(golden::kRaw.data(), 0, w.data(), w.size()) == 0 && wrapWire(golden::kRaw.data(), kMaxRawSize + 1, w.data(), w.size()) == 0,
              "wrapWire refuses an empty or over-long raw frame");
    }

    Frame back;
    check(decodeRaw(kGoldenRaw.data(), kGoldenRaw.size(), back) == DecodeStatus::Ok && same(back, goldenFrame()), "golden raw bytes decode to the frame");

    bool roundTrip = true;
    bool wireRoundTrip = true;
    for (uint32_t seed = 0; seed < 2000; ++seed) {
        const Frame f = varied(seed);
        std::array<uint8_t, kMaxRawSize> r{};
        const size_t n = encodeRaw(f, r.data(), r.size());
        Frame g;
        roundTrip = roundTrip && n == kHeaderSize + f.length + kCrcSize && decodeRaw(r.data(), n, g) == DecodeStatus::Ok && same(f, g);
        StreamDecoder d;
        Frame h;
        size_t rej = 0;
        wireRoundTrip = wireRoundTrip && feedAll(d, wireOf(f), h, &rej) == 1 && rej == 0 && same(f, h);
    }
    check(roundTrip, "2000 varied frames (0 to 48 payload bytes, many zeros) round-trip through the raw format");
    check(wireRoundTrip, "the same frames round-trip through the wire format and the stream decoder");

    /* Every single flipped bit of a raw frame is refused (CRC-16 detects all single-bit errors). */
    bool allBits = true;
    for (size_t bit = 0; bit < kGoldenRaw.size() * 8; ++bit) {
        std::vector<uint8_t> bad = kGoldenRaw;
        bad[bit / 8] = static_cast<uint8_t>(bad[bit / 8] ^ (1U << (bit % 8)));
        Frame x;
        allBits = allBits && decodeRaw(bad.data(), bad.size(), x) != DecodeStatus::Ok;
    }
    check(allBits, "every single-bit error in the golden frame is refused");

    /* The same on the wire: a flipped bit in the stream never yields a frame equal to a different valid one. */
    bool wireBits = true;
    for (size_t bit = 0; bit < (kGoldenWire.size() - 1) * 8; ++bit) {
        std::vector<uint8_t> bad = kGoldenWire;
        bad[bit / 8] = static_cast<uint8_t>(bad[bit / 8] ^ (1U << (bit % 8)));
        StreamDecoder d;
        Frame x;
        size_t rej = 0;
        const size_t frames = feedAll(d, bad, x, &rej);
        wireBits = wireBits && frames == 0;
    }
    check(wireBits, "every single-bit error in the golden wire bytes yields no frame");

    /* Field checks. */
    std::vector<uint8_t> bad = kGoldenRaw;
    Frame x;
    check(decodeRaw(kGoldenRaw.data(), 5, x) == DecodeStatus::TooShort, "a short buffer is TooShort");
    bad = kGoldenRaw;
    bad.pop_back();
    check(decodeRaw(bad.data(), bad.size(), x) == DecodeStatus::BadLength, "a missing byte is BadLength");
    bad = kGoldenRaw;
    bad[kGoldenRaw.size() - 1] ^= 0x01;
    check(decodeRaw(bad.data(), bad.size(), x) == DecodeStatus::BadCrc, "a wrong CRC is BadCrc");
    {  /* a frame with a valid CRC but another version, and another with channel 2 */
        Frame f = goldenFrame();
        std::array<uint8_t, kMaxRawSize> r{};
        size_t n = encodeRaw(f, r.data(), r.size());
        r[0] = 2;
        const uint16_t c = crc16(r.data(), n - kCrcSize);
        r[n - 2] = static_cast<uint8_t>(c & 0xFFU);
        r[n - 1] = static_cast<uint8_t>(c >> 8);
        check(decodeRaw(r.data(), n, x) == DecodeStatus::BadVersion, "another version with a valid CRC is BadVersion");
        n = encodeRaw(f, r.data(), r.size());
        r[2] = 2;
        const uint16_t c2 = crc16(r.data(), n - kCrcSize);
        r[n - 2] = static_cast<uint8_t>(c2 & 0xFFU);
        r[n - 1] = static_cast<uint8_t>(c2 >> 8);
        check(decodeRaw(r.data(), n, x) == DecodeStatus::BadChannel, "channel 2 with a valid CRC is BadChannel");
    }
    {
        Frame f = goldenFrame();
        f.length = kMaxPayload + 1;
        std::array<uint8_t, 200> r{};
        check(encodeRaw(f, r.data(), r.size()) == 0, "a payload over the maximum is not encoded");
        f.length = 4;
        check(encodeRaw(f, r.data(), 20) == 0, "a too small capacity is not encoded");
    }
    {  /* maximum payload */
        Frame f = varied(1);
        f.length = kMaxPayload;
        const std::vector<uint8_t> w = wireOf(f);
        StreamDecoder d;
        Frame h;
        size_t rej = 0;
        check(w.size() == kMaxWireSize && feedAll(d, w, h, &rej) == 1 && same(f, h), "a frame with the maximum payload is exactly kMaxWireSize and passes");
    }

    /* COBS on its own. */
    {
        const std::vector<uint8_t> in = {0, 0, 0};
        std::array<uint8_t, 8> out{};
        const size_t n = cobsEncode(in.data(), in.size(), out.data(), out.size());
        const std::vector<uint8_t> expect = {1, 1, 1, 1};
        check(std::vector<uint8_t>(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(n)) == expect, "COBS of three zero bytes is 01 01 01 01");
        std::array<uint8_t, 8> back2{};
        check(cobsDecode(out.data(), n, back2.data(), back2.size()) == 3 && back2[0] == 0 && back2[1] == 0 && back2[2] == 0, "and it decodes back");
        std::vector<uint8_t> big(254, 0x55);
        std::array<uint8_t, 300> o{};
        const size_t m = cobsEncode(big.data(), big.size(), o.data(), o.size());
        check(m == 255 && o[0] == 0xFF, "254 non-zero bytes give one block with code 0xFF");
        std::array<uint8_t, 300> o2{};
        check(cobsDecode(o.data(), m, o2.data(), o2.size()) == 254, "and decode back to 254 bytes");
        check(cobsEncode(big.data(), 255, o.data(), o.size()) == 0 && cobsEncode(in.data(), 0, out.data(), out.size()) == 0, "empty and over-long input are refused");
        const std::vector<uint8_t> zeroInside = {3, 1, 0};
        check(cobsDecode(zeroInside.data(), zeroInside.size(), out.data(), out.size()) == 0, "a zero byte inside encoded data is refused");
        const std::vector<uint8_t> pastEnd = {5, 1, 2};
        check(cobsDecode(pastEnd.data(), pastEnd.size(), out.data(), out.size()) == 0, "a length code running past the end is refused");
    }

    /* The stream decoder against damage. */
    {
        std::vector<uint8_t> stream;
        for (uint32_t i = 0; i < 5; ++i) {
            const std::vector<uint8_t> w = wireOf(varied(100 + i));
            stream.insert(stream.end(), w.begin(), w.end());
        }
        StreamDecoder d;
        Frame last;
        size_t rej = 0;
        check(feedAll(d, stream, last, &rej) == 5 && rej == 0, "five frames back to back give five frames");

        /* lose one byte in the third frame: exactly that frame is lost */
        std::vector<uint8_t> damaged;
        for (uint32_t i = 0; i < 5; ++i) {
            std::vector<uint8_t> w = wireOf(varied(100 + i));
            if (i == 2) {
                w.erase(w.begin() + 5);
            }
            damaged.insert(damaged.end(), w.begin(), w.end());
        }
        StreamDecoder d2;
        rej = 0;
        const size_t got = feedAll(d2, damaged, last, &rej);
        check(got == 4 && rej == 1 && same(last, varied(104)), "a lost byte costs one frame; the next four are intact and the last one is the fifth");

        /* garbage without any delimiter, longer than the buffer, then a good frame */
        std::vector<uint8_t> noise(1000, 0x7E);
        const std::vector<uint8_t> w = wireOf(goldenFrame());
        noise.push_back(0);
        noise.insert(noise.end(), w.begin(), w.end());
        StreamDecoder d3;
        rej = 0;
        check(feedAll(d3, noise, last, &rej) == 1 && rej == 1 && same(last, goldenFrame()), "1000 bytes of noise are refused once (TooLong) and the next frame still passes");
        check(d3.lastRejection() == DecodeStatus::TooLong, "and the reason is TooLong");

        /* repeated delimiters and a frame with a bad CRC give no frame and a reason */
        StreamDecoder d4;
        std::vector<uint8_t> two = {0, 0, 0};
        rej = 0;
        check(feedAll(d4, two, last, &rej) == 0 && rej == 0, "empty frames (repeated delimiters) are ignored");
        std::vector<uint8_t> flipped = kGoldenWire;
        flipped[kGoldenWire.size() - 3] ^= 0x10;
        rej = 0;
        check(feedAll(d4, flipped, last, &rej) == 0 && rej == 1 && d4.lastRejection() != DecodeStatus::Ok, "a damaged frame is rejected with a reason");
    }

    std::cout << (failures == 0 ? "ALL PASS\n" : "FAILURES\n");
    return failures == 0 ? 0 : 1;
}
