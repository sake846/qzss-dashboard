#pragma once
#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

namespace QzssDcr {
struct RegionGroup {
    std::string original, heading;
    std::vector<std::string> regions;
};
struct NankaiPages {
    uint64_t key=0, received=0;
    uint32_t started=0;
    bool waiting=false;
    char text[63][18]{};
};
time_t issueTime(const uint8_t *frame,time_t reference=0);
bool formatDcrMessage(const uint8_t *, std::string &, time_t issued=0, NankaiPages *assembly=nullptr,
                      std::vector<std::string> *instructions=nullptr, std::vector<std::string> *targets=nullptr,
                      std::vector<RegionGroup> *regionGroups=nullptr);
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
