#pragma once

#ifndef _LITTLEFSLAYOUT_h
#define _LITTLEFSLAYOUT_h

#include <cstddef>
#include <cstdint>
#include <cstring>

/// Recognizes a LittleFS file system from its raw bytes, for when it can't be mounted. LittleFS keeps
/// two copies of its superblock, in the first two blocks. Each starts with a 4-byte revision count
/// and a 4-byte tag, then the text "littlefs".
namespace LittleFsLayout {
    /// The flash's erase size, which both the board and uploadfs images use as the block size
    constexpr size_t BlockSize = 4096;
    constexpr size_t MagicOffset = 8;
    /// How much of a block has to be read to recognize it
    constexpr size_t HeadLength = 16;

    /// True if either block, given by its first HeadLength bytes, holds a superblock. One is enough:
    /// a crash or bad flash can damage the other, and the files may still be recoverable. False means
    /// no LittleFS was ever there: blank flash, or something else such as the factory's FAT image.
    inline bool hasSuperblock(const uint8_t* firstBlock, const uint8_t* secondBlock) {
        constexpr char Magic[] = "littlefs";
        static_assert(MagicOffset + sizeof(Magic) - 1 == HeadLength, "the magic must be within the bytes read");
        return memcmp(firstBlock + MagicOffset, Magic, sizeof(Magic) - 1) == 0
            || memcmp(secondBlock + MagicOffset, Magic, sizeof(Magic) - 1) == 0;
    }
}

#endif
