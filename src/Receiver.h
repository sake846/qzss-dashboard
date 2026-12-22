#pragma once
#include "QzqsmParser.h"
#include "QzssFrameBits.h"
#include "QzssReportId.h"
#include "QzssMessageFormat.h"
#include <string>

inline bool validL1s(const uint8_t *frame) {
    if (frame[0] != 0x53 && frame[0] != 0x9a && frame[0] != 0xc6) return false;
    uint32_t crc = 0;
    for (int i = 0; i < 226; ++i) {
        bool feedback = (crc >> 23) != QzssDcr::getBit(frame, i);
        crc = (crc << 1) & 0xffffff;
        if (feedback) crc ^= 0x864cfb;
    }
    return crc == QzssDcr::getBits(frame, 226, 24);
}

inline unsigned satellite(unsigned id) {
    if (id <= 10) return id ? id : 10;
    if (id >= 55 && id <= 64) return id - 54;
    if (id >= 183 && id <= 192) return id - 182;
    if (id >= 193 && id <= 202) return id - 192;
    return 0;
}

struct Report {
    uint64_t id;
    uint8_t hazard;
    unsigned sv, repeats;
    bool training;
    time_t received;
    std::string text;
};

class Receiver {
    Qzqsm::Parser parser;
    Qzqsm::Message msg;
    Report history[16]{};
    unsigned head = 0;
public:
    unsigned count = 0, qsm = 0, valid = 0, mt43 = 0, badNmea = 0, badFrame = 0, failed = 0;
    unsigned sv = 0, mt = 0;
    uint32_t lastValid = 0, lastQsm = 0;
    uint16_t displayMask = 0x7fff;
    const Report &at(unsigned offset) const { return history[(head + offset) % 16]; }

    void setDisplayMask(uint16_t mask) {
        if (displayMask == mask) return;
        displayMask = mask;
        Report kept[16]{};
        unsigned keptCount = 0;
        for (unsigned i = 0; i < count; ++i) {
            const auto &report = at(i);
            if (displayMask & (1u << report.hazard)) kept[keptCount++] = report;
        }
        head = 0;
        count = keptCount;
        for (unsigned i = 0; i < keptCount; ++i) history[i] = std::move(kept[i]);
    }

    // True only for a newly decoded bulletin.
    bool feed(uint8_t byte, uint32_t now) {
        using namespace QzssDcr;
        auto result = parser.feed(byte, msg);
        if (result == Qzqsm::Result::None) return false;
        if (result == Qzqsm::Result::BadChecksum || result == Qzqsm::Result::BadFormat) {
            ++badNmea;
            return false;
        }
        ++qsm;
        lastQsm = now;
        if (result == Qzqsm::Result::Empty) return false;
        auto frame = msg.frame;
        if (!satellite(msg.satelliteId) || !validL1s(frame)) {
            ++badFrame;
            return false;
        }
        ++valid;
        lastValid = now;
        sv = satellite(msg.satelliteId);
        mt = frame[1] >> 2;
        if (mt != 43) return false;
        ++mt43;
        const uint8_t hazard = static_cast<uint8_t>(getBits(frame, 17, 4));
        if (!(displayMask & (1u << hazard))) return false;
        auto id = reportId(frame);
        for (unsigned i = 0; i < count; ++i) {
            if (at(i).id == id) {
                ++history[(head + i) % 16].repeats;
                return false;
            }
        }
        std::string body;
        if (!formatDcrMessage(frame, body) || body.empty()) {
            ++failed;
            return false;
        }
        head = (head + 15) % 16;
        if (count < 16) ++count;
        auto &report = history[head];
        report = {id, hazard, sv, 1, getBits(frame, 14, 3) == 7, receiverTime(), std::move(body)};
        return true;
    }
};
