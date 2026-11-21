/* Reads a byte stream on standard input, decodes it with the same StreamDecoder the Pi will use and prints one line per frame or per refusal.
 *   stty -F /dev/ttyUSB1 115200 raw -echo; cat /dev/ttyUSB1 | frame_dump
 * Opening the port can reset the ESP32 (docs/architecture/vehicle_architecture.md); that is expected here. Ends at the end of the input. */
#include <cstdint>
#include <cstdio>

#include "frame.hpp"

using namespace sdv::link;

int main()
{
    StreamDecoder decoder;
    unsigned long frames = 0;
    unsigned long refused = 0;
    for (int c = std::getchar(); c != EOF; c = std::getchar()) {
        Frame f;
        const FeedResult r = decoder.feed(static_cast<uint8_t>(c), f);
        if (r == FeedResult::Frame) {
            ++frames;
            std::printf("unit %3u  %s  type %3u  counter %10lu  t %10lu ms  tag %5u  payload", f.unit, f.channel == Channel::Data ? "data" : "test", f.type,
                        static_cast<unsigned long>(f.counter), static_cast<unsigned long>(f.timestampMs), f.testTag);
            for (size_t i = 0; i < f.length; ++i) {
                std::printf(" %02X", f.payload[i]);
            }
            std::printf("\n");
        } else if (r == FeedResult::Rejected) {
            ++refused;
            std::printf("refused: %s\n", statusName(decoder.lastRejection()));
        }
        std::fflush(stdout);
    }
    std::printf("end of input: %lu frames, %lu refused\n", frames, refused);
    return 0;
}
