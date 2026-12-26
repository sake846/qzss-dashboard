#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace GnssDcrInput {

enum class Model : uint8_t { UbloxM10, Ag3335 };

class Parser {
    enum class UbxState : uint8_t { Sync1, Sync2, Class, Id, LengthLow, LengthHigh, Payload, ChecksumA, ChecksumB };

    UbxState ubxState = UbxState::Sync1;
    uint8_t ubxClass = 0;
    uint8_t ubxId = 0;
    uint8_t ubxChecksumA = 0;
    uint8_t ubxChecksumB = 0;
    uint8_t ubxReceivedChecksumA = 0;
    uint16_t ubxLength = 0;
    uint16_t ubxPosition = 0;
    uint8_t ubxPayload[256]{};
    bool ubxTooLarge = false;

    uint8_t airohaFrame[60]{};
    uint8_t airohaSize = 0;
    bool airohaEscaped = false;

    static void setBit(uint8_t *frame, uint16_t bit, uint8_t value) {
        if (value) frame[bit / 8] |= static_cast<uint8_t>(1u << (7 - bit % 8));
    }

    static uint32_t crc24q(const uint8_t *frame) {
        uint32_t crc = 0;
        for (uint16_t bit = 0; bit < 226; ++bit) {
            const bool feedback = ((crc >> 23) & 1u) != ((frame[bit / 8] >> (7 - bit % 8)) & 1u);
            crc = (crc << 1) & 0xffffffu;
            if (feedback) crc ^= 0x864cfbu;
        }
        return crc;
    }

    void resetUbx() {
        ubxState = UbxState::Sync1;
        ubxLength = 0;
        ubxPosition = 0;
        ubxTooLarge = false;
        ubxChecksumA = ubxChecksumB = 0;
    }

    void checksum(uint8_t value) {
        ubxChecksumA = static_cast<uint8_t>(ubxChecksumA + value);
        ubxChecksumB = static_cast<uint8_t>(ubxChecksumB + ubxChecksumA);
    }

    bool finishUbx(uint8_t *frame, uint8_t &satelliteId) {
        if (ubxTooLarge || ubxClass != 0x02 || ubxId != 0x13 || ubxLength < 40) return false;
        if (ubxPayload[0] != 5 || ubxPayload[2] != 1 || ubxPayload[4] < 8 ||
            ubxLength != 8 + static_cast<uint16_t>(ubxPayload[4]) * 4) return false;
        satelliteId = ubxPayload[1];
        for (uint8_t word = 0; word < 8; ++word) {
            const uint16_t offset = static_cast<uint16_t>(8 + word * 4);
            frame[word * 4] = ubxPayload[offset + 3];
            frame[word * 4 + 1] = ubxPayload[offset + 2];
            frame[word * 4 + 2] = ubxPayload[offset + 1];
            frame[word * 4 + 3] = ubxPayload[offset];
        }
        return true;
    }

    bool feedUbx(uint8_t value, uint8_t *frame, uint8_t &satelliteId) {
        switch (ubxState) {
        case UbxState::Sync1:
            if (value == 0xb5) ubxState = UbxState::Sync2;
            break;
        case UbxState::Sync2:
            if (value == 0x62) ubxState = UbxState::Class;
            else ubxState = value == 0xb5 ? UbxState::Sync2 : UbxState::Sync1;
            break;
        case UbxState::Class:
            ubxClass = value; checksum(value); ubxState = UbxState::Id; break;
        case UbxState::Id:
            ubxId = value; checksum(value); ubxState = UbxState::LengthLow; break;
        case UbxState::LengthLow:
            ubxLength = value; checksum(value); ubxState = UbxState::LengthHigh; break;
        case UbxState::LengthHigh:
            ubxLength |= static_cast<uint16_t>(value) << 8;
            checksum(value);
            ubxTooLarge = ubxLength > sizeof(ubxPayload);
            ubxPosition = 0;
            ubxState = ubxLength ? UbxState::Payload : UbxState::ChecksumA;
            break;
        case UbxState::Payload:
            checksum(value);
            if (!ubxTooLarge) ubxPayload[ubxPosition] = value;
            if (++ubxPosition == ubxLength) ubxState = UbxState::ChecksumA;
            break;
        case UbxState::ChecksumA:
            ubxReceivedChecksumA = value;
            ubxState = UbxState::ChecksumB;
            break;
        case UbxState::ChecksumB: {
            const bool valid = value == ubxChecksumB && ubxReceivedChecksumA == ubxChecksumA;
            const bool result = valid && finishUbx(frame, satelliteId);
            resetUbx();
            return result;
        }
        }
        return false;
    }

    bool feedAiroha(uint8_t value, uint8_t *frame, uint8_t &satelliteId) {
        if (!airohaSize) {
            if (value == 0x04) airohaFrame[airohaSize++] = value;
            return false;
        }
        if (airohaSize == 1) {
            if (value == 0x24) airohaFrame[airohaSize++] = value;
            else {
                airohaSize = value == 0x04 ? 1 : 0;
                if (airohaSize) airohaFrame[0] = value;
            }
            return false;
        }

        const uint8_t length = airohaSize >= 6 ? airohaFrame[4] : 0;
        const uint8_t terminatorIndex = length ? static_cast<uint8_t>(7 + length) : 0;
        if (terminatorIndex && airohaSize < terminatorIndex) {
            if (airohaEscaped) {
                value ^= 0xff;
                airohaEscaped = false;
            } else if (value == 0x77) {
                airohaEscaped = true;
                return false;
            }
        }
        if (airohaSize >= sizeof(airohaFrame)) {
            airohaSize = 0;
            airohaEscaped = false;
            return false;
        }
        airohaFrame[airohaSize++] = value;

        if (airohaSize == 6 && (airohaFrame[5] != 0 || airohaFrame[4] > 50)) {
            airohaSize = 0;
            airohaEscaped = false;
            return false;
        }
        if (airohaSize < 6 || airohaSize != static_cast<uint8_t>(9 + airohaFrame[4])) return false;

        uint8_t checksumValue = 0;
        const uint8_t end = static_cast<uint8_t>(7 + airohaFrame[4]);
        for (uint8_t i = 2; i < end; ++i) checksumValue ^= airohaFrame[i];
        const bool valid = airohaFrame[2] == 0xe1 && airohaFrame[3] == 0x07 && airohaFrame[4] == 36 &&
                           airohaFrame[end] == 0xaa && airohaFrame[end + 1] == 0x44 && checksumValue == 0;
        if (!valid) {
            airohaSize = 0;
            airohaEscaped = false;
            return false;
        }

        const uint8_t messageType = airohaFrame[7];
        satelliteId = airohaFrame[6];
        if (messageType != 43 && messageType != 44) {
            airohaSize = 0;
            airohaEscaped = false;
            return false;
        }
        if (messageType == 44) {
            const uint8_t *data = airohaFrame + 14;
            bool allZero = (data[26] & 0xf0) == 0;
            for (uint8_t i = 0; i < 26 && allZero; ++i) allZero = data[i] == 0;
            if (allZero) {
                airohaSize = 0;
                airohaEscaped = false;
                return false;
            }
        }
        std::memset(frame, 0, 32);
        frame[0] = 0x53;
        for (uint8_t bit = 0; bit < 6; ++bit)
            setBit(frame, 8 + bit, static_cast<uint8_t>((messageType >> (5 - bit)) & 1));
        const uint8_t *data = airohaFrame + 14;
        for (uint16_t bit = 0; bit < 212; ++bit)
            setBit(frame, 14 + bit, static_cast<uint8_t>((data[bit / 8] >> (7 - bit % 8)) & 1));
        const uint32_t crc = crc24q(frame);
        for (uint8_t bit = 0; bit < 24; ++bit)
            setBit(frame, 226 + bit, static_cast<uint8_t>((crc >> (23 - bit)) & 1));
        airohaSize = 0;
        airohaEscaped = false;
        return true;
    }

  public:
    void reset() {
        resetUbx();
        airohaSize = 0;
        airohaEscaped = false;
    }

    bool feed(uint8_t value, Model model, uint8_t *frame, uint8_t &satelliteId) {
        return model == Model::UbloxM10 ? feedUbx(value, frame, satelliteId)
                                        : feedAiroha(value, frame, satelliteId);
    }
};

} // namespace GnssDcrInput
