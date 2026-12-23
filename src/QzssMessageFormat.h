#pragma once
#include <cstdint>
#include <ctime>
#include <string>

namespace QzssDcr {
time_t issueTime(const uint8_t *frame);
bool formatDcrMessage(const uint8_t *, std::string &);
uint32_t receiverMillis();
inline time_t receiverTime() {
    auto now = time(nullptr);
    return now >= 1577836800 ? now : 0;
}
// The device and host tests both run in fixed JST without daylight saving.
inline time_t utcEpoch(const tm *utc) {
    tm copy = *utc;
    copy.tm_hour += 9;
    return mktime(&copy);
}
}
