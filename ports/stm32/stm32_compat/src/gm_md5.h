#pragma once
// SQ-02 stage 2 (STM32-PORT.md 13.6): MD5 (RFC 1321) for the bootloader, which checks a received image against the MD5 the
// module sent in BEGIN before it writes the slot header. A plain implementation of the RFC's algorithm: no tables beyond the
// 64 sine constants, no heap, no library calls, so it runs from the bootloader's SRAM copy. MD5 is used here as a checksum the
// module already computes, not for security. Pure: test/test_boot_receiver checks it against the RFC's test vectors.
#include <stddef.h>
#include <stdint.h>

namespace gm_md5 {

inline constexpr size_t DIGEST_LEN = 16;

class Context {
  public:
    void update(const uint8_t *data, size_t length) {
        for (size_t i = 0; i < length; ++i) {
            block_[used_++] = data[i];
            if (used_ == 64) {
                transform(block_);
                used_ = 0;
            }
        }
        bytes_ += length;
    }

    void finish(uint8_t digest[DIGEST_LEN]) {
        const uint64_t bits = bytes_ * 8u;
        const uint8_t one = 0x80;
        update(&one, 1);
        const uint8_t zero = 0;
        while (used_ != 56)
            update(&zero, 1);
        uint8_t length[8];
        for (int i = 0; i < 8; ++i)
            length[i] = static_cast<uint8_t>(bits >> (8 * i));
        update(length, 8);
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j)
                digest[4 * i + j] = static_cast<uint8_t>(state_[i] >> (8 * j));
    }

  private:
    uint32_t state_[4] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u};
    uint64_t bytes_ = 0;
    uint8_t block_[64] = {};
    size_t used_ = 0;

    static uint32_t rotl(uint32_t x, uint32_t n) { return (x << n) | (x >> (32u - n)); }

    void transform(const uint8_t block[64]) {
        // K[i] = floor(abs(sin(i + 1)) * 2^32), RFC 1321 section 3.4.
        static const uint32_t K[64] = {
            0xD76AA478u, 0xE8C7B756u, 0x242070DBu, 0xC1BDCEEEu, 0xF57C0FAFu, 0x4787C62Au, 0xA8304613u, 0xFD469501u,
            0x698098D8u, 0x8B44F7AFu, 0xFFFF5BB1u, 0x895CD7BEu, 0x6B901122u, 0xFD987193u, 0xA679438Eu, 0x49B40821u,
            0xF61E2562u, 0xC040B340u, 0x265E5A51u, 0xE9B6C7AAu, 0xD62F105Du, 0x02441453u, 0xD8A1E681u, 0xE7D3FBC8u,
            0x21E1CDE6u, 0xC33707D6u, 0xF4D50D87u, 0x455A14EDu, 0xA9E3E905u, 0xFCEFA3F8u, 0x676F02D9u, 0x8D2A4C8Au,
            0xFFFA3942u, 0x8771F681u, 0x6D9D6122u, 0xFDE5380Cu, 0xA4BEEA44u, 0x4BDECFA9u, 0xF6BB4B60u, 0xBEBFBC70u,
            0x289B7EC6u, 0xEAA127FAu, 0xD4EF3085u, 0x04881D05u, 0xD9D4D039u, 0xE6DB99E5u, 0x1FA27CF8u, 0xC4AC5665u,
            0xF4292244u, 0x432AFF97u, 0xAB9423A7u, 0xFC93A039u, 0x655B59C3u, 0x8F0CCC92u, 0xFFEFF47Du, 0x85845DD1u,
            0x6FA87E4Fu, 0xFE2CE6E0u, 0xA3014314u, 0x4E0811A1u, 0xF7537E82u, 0xBD3AF235u, 0x2AD7D2BBu, 0xEB86D391u};
        static const uint8_t S[4][4] = {{7, 12, 17, 22}, {5, 9, 14, 20}, {4, 11, 16, 23}, {6, 10, 15, 21}};

        uint32_t m[16];
        for (int i = 0; i < 16; ++i)
            m[i] = static_cast<uint32_t>(block[4 * i]) | static_cast<uint32_t>(block[4 * i + 1]) << 8 |
                   static_cast<uint32_t>(block[4 * i + 2]) << 16 | static_cast<uint32_t>(block[4 * i + 3]) << 24;
        uint32_t a = state_[0], b = state_[1], c = state_[2], d = state_[3];
        for (uint32_t i = 0; i < 64; ++i) {
            const uint32_t round = i / 16;
            uint32_t f;
            uint32_t g;
            if (round == 0) {
                f = (b & c) | (~b & d);
                g = i;
            } else if (round == 1) {
                f = (d & b) | (~d & c);
                g = (5 * i + 1) % 16;
            } else if (round == 2) {
                f = b ^ c ^ d;
                g = (3 * i + 5) % 16;
            } else {
                f = c ^ (b | ~d);
                g = (7 * i) % 16;
            }
            const uint32_t next = d;
            d = c;
            c = b;
            b = b + rotl(a + f + K[i] + m[g], S[round][i % 4]);
            a = next;
        }
        state_[0] += a;
        state_[1] += b;
        state_[2] += c;
        state_[3] += d;
    }
};

} // namespace gm_md5
