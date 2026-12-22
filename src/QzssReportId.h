#pragma once

#include <cstdint>


namespace QzssDcr
{
inline constexpr uint64_t FNV_OFFSET = 14695981039346656037ULL;
inline constexpr uint64_t FNV_PRIME = 1099511628211ULL;
inline uint64_t reportId(const uint8_t *frame)
{
    uint64_t hash = FNV_OFFSET;
    const auto add = [&hash](uint8_t byte) { hash = (hash ^ byte) * FNV_PRIME; };
    for (unsigned i = 1; i < 27; ++i)
        add(frame[i]);
    add(frame[27] & 0xf0);
    return hash >> 16;
}

} // namespace QzssDcr
