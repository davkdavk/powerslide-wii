#ifndef POWERSLIDE_ENDIAN_H
#define POWERSLIDE_ENDIAN_H

#include <cstdint>
#include <cstring>

/**
 * Powerslide's data files are little endian. These read them correctly on any
 * host, so loaders do not need a separate Wii branch.
 */
namespace Endian
{
    inline std::uint16_t fromLE16(const void* p)
    {
        const unsigned char* b = static_cast<const unsigned char*>(p);
        return static_cast<std::uint16_t>(b[0] | (b[1] << 8));
    }

    inline std::uint32_t fromLE32(const void* p)
    {
        const unsigned char* b = static_cast<const unsigned char*>(p);
        return static_cast<std::uint32_t>(b[0]) | (static_cast<std::uint32_t>(b[1]) << 8) |
              (static_cast<std::uint32_t>(b[2]) << 16) | (static_cast<std::uint32_t>(b[3]) << 24);
    }

    inline std::uint32_t swap32(std::uint32_t v)
    {
        return (v >> 24) | ((v >> 8) & 0x0000FF00u) | ((v << 8) & 0x00FF0000u) | (v << 24);
    }

    inline float asFloat(std::uint32_t bits)
    {
        float f;
        std::memcpy(&f, &bits, sizeof(f));
        return f;
    }

    template <typename StreamPtr>
    std::uint32_t readLE32(const StreamPtr& stream)
    {
        unsigned char b[4] = {0, 0, 0, 0};
        stream->read(b, 4);
        return fromLE32(b);
    }
}

#endif
