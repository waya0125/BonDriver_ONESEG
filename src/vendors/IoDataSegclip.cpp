// SPDX-License-Identifier: MIT
// Copyright (c) 2026 waya0125
#include "vendors/IoDataSegclip.hpp"

#include <algorithm>
#include <cstring>
#include <cwctype>

namespace oneseg::iodata {

namespace {

constexpr uint8_t kIP[64] = {
    58, 50, 42, 34, 26, 18, 10, 2, 60, 52, 44, 36, 28, 20, 12, 4,
    62, 54, 46, 38, 30, 22, 14, 6, 64, 56, 48, 40, 32, 24, 16, 8,
    57, 49, 41, 33, 25, 17,  9, 1, 59, 51, 43, 35, 27, 19, 11, 3,
    61, 53, 45, 37, 29, 21, 13, 5, 63, 55, 47, 39, 31, 23, 15, 7,
};

constexpr uint8_t kFP[64] = {
    40, 8, 48, 16, 56, 24, 64, 32, 39, 7, 47, 15, 55, 23, 63, 31,
    38, 6, 46, 14, 54, 22, 62, 30, 37, 5, 45, 13, 53, 21, 61, 29,
    36, 4, 44, 12, 52, 20, 60, 28, 35, 3, 43, 11, 51, 19, 59, 27,
    34, 2, 42, 10, 50, 18, 58, 26, 33, 1, 41,  9, 49, 17, 57, 25,
};

constexpr uint8_t kE[48] = {
    32,  1,  2,  3,  4,  5,  4,  5,  6,  7,  8,  9,
     8,  9, 10, 11, 12, 13, 12, 13, 14, 15, 16, 17,
    16, 17, 18, 19, 20, 21, 20, 21, 22, 23, 24, 25,
    24, 25, 26, 27, 28, 29, 28, 29, 30, 31, 32,  1,
};

constexpr uint8_t kP[32] = {
    16,  7, 20, 21, 29, 12, 28, 17,  1, 15, 23, 26,  5, 18, 31, 10,
     2,  8, 24, 14, 32, 27,  3,  9, 19, 13, 30,  6, 22, 11,  4, 25,
};

constexpr uint8_t kPC1[56] = {
    57, 49, 41, 33, 25, 17,  9,  1, 58, 50, 42, 34, 26, 18,
    10,  2, 59, 51, 43, 35, 27, 19, 11,  3, 60, 52, 44, 36,
    63, 55, 47, 39, 31, 23, 15,  7, 62, 54, 46, 38, 30, 22,
    14,  6, 61, 53, 45, 37, 29, 21, 13,  5, 28, 20, 12,  4,
};

constexpr uint8_t kPC2[48] = {
    14, 17, 11, 24,  1,  5,  3, 28, 15,  6, 21, 10,
    23, 19, 12,  4, 26,  8, 16,  7, 27, 20, 13,  2,
    41, 52, 31, 37, 47, 55, 30, 40, 51, 45, 33, 48,
    44, 49, 39, 56, 34, 53, 46, 42, 50, 36, 29, 32,
};

constexpr uint8_t kShifts[16] = {
    1, 1, 2, 2, 2, 2, 2, 2, 1, 2, 2, 2, 2, 2, 2, 1
};

constexpr uint8_t kSbox[8][64] = {
    {
        14,  4, 13,  1,  2, 15, 11,  8,  3, 10,  6, 12,  5,  9,  0,  7,
         0, 15,  7,  4, 14,  2, 13,  1, 10,  6, 12, 11,  9,  5,  3,  8,
         4,  1, 14,  8, 13,  6,  2, 11, 15, 12,  9,  7,  3, 10,  5,  0,
        15, 12,  8,  2,  4,  9,  1,  7,  5, 11,  3, 14, 10,  0,  6, 13,
    },
    {
        15,  1,  8, 14,  6, 11,  3,  4,  9,  7,  2, 13, 12,  0,  5, 10,
         3, 13,  4,  7, 15,  2,  8, 14, 12,  0,  1, 10,  6,  9, 11,  5,
         0, 14,  7, 11, 10,  4, 13,  1,  5,  8, 12,  6,  9,  3,  2, 15,
        13,  8, 10,  1,  3, 15,  4,  2, 11,  6,  7, 12,  0,  5, 14,  9,
    },
    {
        10,  0,  9, 14,  6,  3, 15,  5,  1, 13, 12,  7, 11,  4,  2,  8,
        13,  7,  0,  9,  3,  4,  6, 10,  2,  8,  5, 14, 12, 11, 15,  1,
        13,  6,  4,  9,  8, 15,  3,  0, 11,  1,  2, 12,  5, 10, 14,  7,
         1, 10, 13,  0,  6,  9,  8,  7,  4, 15, 14,  3, 11,  5,  2, 12,
    },
    {
         7, 13, 14,  3,  0,  6,  9, 10,  1,  2,  8,  5, 11, 12,  4, 15,
        13,  8, 11,  5,  6, 15,  0,  3,  4,  7,  2, 12,  1, 10, 14,  9,
        10,  6,  9,  0, 12, 11,  7, 13, 15,  1,  3, 14,  5,  2,  8,  4,
         3, 15,  0,  6, 10,  1, 13,  8,  9,  4,  5, 11, 12,  7,  2, 14,
    },
    {
         2, 12,  4,  1,  7, 10, 11,  6,  8,  5,  3, 15, 13,  0, 14,  9,
        14, 11,  2, 12,  4,  7, 13,  1,  5,  0, 15, 10,  3,  9,  8,  6,
         4,  2,  1, 11, 10, 13,  7,  8, 15,  9, 12,  5,  6,  3,  0, 14,
        11,  8, 12,  7,  1, 14,  2, 13,  6, 15,  0,  9, 10,  4,  5,  3,
    },
    {
        12,  1, 10, 15,  9,  2,  6,  8,  0, 13,  3,  4, 14,  7,  5, 11,
        10, 15,  4,  2,  7, 12,  9,  5,  6,  1, 13, 14,  0, 11,  3,  8,
         9, 14, 15,  5,  2,  8, 12,  3,  7,  0,  4, 10,  1, 13, 11,  6,
         4,  3,  2, 12,  9,  5, 15, 10, 11, 14,  1,  7,  6,  0,  8, 13,
    },
    {
         4, 11,  2, 14, 15,  0,  8, 13,  3, 12,  9,  7,  5, 10,  6,  1,
        13,  0, 11,  7,  4,  9,  1, 10, 14,  3,  5, 12,  2, 15,  8,  6,
         1,  4, 11, 13, 12,  3,  7, 14, 10, 15,  6,  8,  0,  5,  9,  2,
         6, 11, 13,  8,  1,  4, 10,  7,  9,  5,  0, 15, 14,  2,  3, 12,
    },
    {
        13,  2,  8,  4,  6, 15, 11,  1, 10,  9,  3, 14,  5,  0, 12,  7,
         1, 15, 13,  8, 10,  3,  7,  4, 12,  5,  6, 11,  0, 14,  9,  2,
         7, 11,  4,  1,  9, 12, 14,  2,  0,  6, 10, 13, 15,  3,  5,  8,
         2,  1, 14,  7,  4, 10,  8, 13, 15, 12,  9,  0,  3,  5,  6, 11,
    },
};

constexpr uint8_t kKeyTable[256] = {
    0xfe, 0xff, 0x7f, 0x3f, 0x9f, 0x4f, 0x27, 0x13, 0x09, 0x84, 0x42, 0xa1, 0x50, 0x28, 0x94, 0xca,
    0xe5, 0xf2, 0xf9, 0x7c, 0xbe, 0x5f, 0xaf, 0x57, 0xab, 0x55, 0xaa, 0xd5, 0xea, 0x75, 0x3a, 0x1d,
    0x0e, 0x07, 0x83, 0xc1, 0x60, 0x30, 0x18, 0x8c, 0x46, 0xa3, 0x51, 0xa8, 0xd4, 0x6a, 0x35, 0x9a,
    0xcd, 0x66, 0x33, 0x99, 0x4c, 0xa6, 0xd3, 0xe9, 0xf4, 0xfa, 0xfd, 0x7e, 0xbf, 0xdf, 0xef, 0xf7,
    0x7b, 0x3d, 0x9e, 0xcf, 0x67, 0xb3, 0xd9, 0xec, 0x76, 0xbb, 0xdd, 0xee, 0x77, 0x3b, 0x9d, 0x4e,
    0xa7, 0x53, 0xa9, 0x54, 0x2a, 0x95, 0x4a, 0xa5, 0x52, 0x29, 0x14, 0x8a, 0x45, 0x22, 0x91, 0x48,
    0xa4, 0xd2, 0x69, 0xb4, 0x5a, 0x2d, 0x16, 0x8b, 0xc5, 0x62, 0x31, 0x98, 0xcc, 0xe6, 0x73, 0x39,
    0x9c, 0xce, 0xe7, 0xf3, 0x79, 0x3c, 0x1e, 0x8f, 0xc7, 0x63, 0xb1, 0xd8, 0x6c, 0x36, 0x1b, 0x0d,
    0x86, 0x43, 0x21, 0x10, 0x88, 0x44, 0xa2, 0xd1, 0xe8, 0x74, 0xba, 0x5d, 0xae, 0xd7, 0xeb, 0xf5,
    0x7a, 0xbd, 0xde, 0x6f, 0xb7, 0xdb, 0xed, 0xf6, 0xfb, 0x7d, 0x3e, 0x1f, 0x0f, 0x87, 0xc3, 0x61,
    0xb0, 0x58, 0x2c, 0x96, 0xcb, 0x65, 0xb2, 0x59, 0xac, 0xd6, 0x6b, 0xb5, 0xda, 0x6d, 0xb6, 0x5b,
    0xad, 0x56, 0x2b, 0x15, 0x0a, 0x05, 0x82, 0x41, 0x20, 0x90, 0xc8, 0xe4, 0x72, 0xb9, 0xdc, 0x6e,
    0x37, 0x9b, 0x4d, 0x26, 0x93, 0x49, 0x24, 0x92, 0xc9, 0x64, 0x32, 0x19, 0x0c, 0x06, 0x03, 0x81,
    0xc0, 0xe0, 0x70, 0xb8, 0x5c, 0x2e, 0x97, 0x4b, 0x25, 0x12, 0x89, 0xc4, 0xe2, 0x71, 0x38, 0x1c,
    0x8e, 0x47, 0x23, 0x11, 0x08, 0x04, 0x02, 0x01, 0x80, 0x40, 0xa0, 0xd0, 0x68, 0x34, 0x1a, 0x8d,
    0xc6, 0xe3, 0xf1, 0x78, 0xbc, 0x5e, 0x2f, 0x17, 0x0b, 0x85, 0xc2, 0xe1, 0xf0, 0xf8, 0xfc, 0x00,
};

inline uint64_t Permute(uint64_t val, const uint8_t* table, int count, int width) {
    uint64_t out = 0;
    for (int i = 0; i < count; ++i) {
        out = (out << 1) | ((val >> (width - table[i])) & 1ULL);
    }
    return out;
}

inline uint64_t LoadBe64(const uint8_t b[8]) {
    return (uint64_t(b[0]) << 56) | (uint64_t(b[1]) << 48) |
           (uint64_t(b[2]) << 40) | (uint64_t(b[3]) << 32) |
           (uint64_t(b[4]) << 24) | (uint64_t(b[5]) << 16) |
           (uint64_t(b[6]) <<  8) |  uint64_t(b[7]);
}

inline void StoreBe64(uint64_t v, uint8_t b[8]) {
    b[0] = static_cast<uint8_t>(v >> 56);
    b[1] = static_cast<uint8_t>(v >> 48);
    b[2] = static_cast<uint8_t>(v >> 40);
    b[3] = static_cast<uint8_t>(v >> 32);
    b[4] = static_cast<uint8_t>(v >> 24);
    b[5] = static_cast<uint8_t>(v >> 16);
    b[6] = static_cast<uint8_t>(v >>  8);
    b[7] = static_cast<uint8_t>(v);
}

inline void StoreLe32(uint32_t v, uint8_t b[4]) {
    b[0] = static_cast<uint8_t>(v);
    b[1] = static_cast<uint8_t>(v >> 8);
    b[2] = static_cast<uint8_t>(v >> 16);
    b[3] = static_cast<uint8_t>(v >> 24);
}

inline uint32_t LoadLe32(const uint8_t b[4]) {
    return uint32_t(b[0]) | (uint32_t(b[1]) << 8) |
           (uint32_t(b[2]) << 16) | (uint32_t(b[3]) << 24);
}

inline uint32_t LoadBe32(const uint8_t b[4]) {
    return (uint32_t(b[0]) << 24) | (uint32_t(b[1]) << 16) |
           (uint32_t(b[2]) << 8)  |  uint32_t(b[3]);
}

inline void Bswap4(const uint8_t src[4], uint8_t dst[4]) {
    uint8_t a = src[0], b = src[1], c = src[2], d = src[3];
    dst[0] = d;
    dst[1] = c;
    dst[2] = b;
    dst[3] = a;
}

} // namespace

DesSchedule DesMakeSchedule(const uint8_t key[8]) {
    DesSchedule sched;
    uint64_t k64 = LoadBe64(key);
    uint64_t k56 = Permute(k64, kPC1, 56, 64);
    uint32_t c = static_cast<uint32_t>((k56 >> 28) & 0x0FFFFFFFULL);
    uint32_t d = static_cast<uint32_t>(k56 & 0x0FFFFFFFULL);
    for (int i = 0; i < 16; ++i) {
        uint8_t sh = kShifts[i];
        c = ((c << sh) | (c >> (28 - sh))) & 0x0FFFFFFFU;
        d = ((d << sh) | (d >> (28 - sh))) & 0x0FFFFFFFU;
        uint64_t cd = (uint64_t(c) << 28) | uint64_t(d);
        sched.subkeys[i] = Permute(cd, kPC2, 48, 56);
    }
    return sched;
}

void DesCryptBlock(const uint8_t in[8], uint8_t out[8], const DesSchedule& ks, bool decrypt) {
    uint64_t x = Permute(LoadBe64(in), kIP, 64, 64);
    uint32_t l = static_cast<uint32_t>(x >> 32);
    uint32_t r = static_cast<uint32_t>(x & 0xFFFFFFFFU);

    for (int round = 0; round < 16; ++round) {
        uint64_t k48 = ks.subkeys[decrypt ? (15 - round) : round];
        uint64_t er = Permute(r, kE, 48, 32) ^ k48;
        uint32_t s_out = 0;
        for (int i = 0; i < 8; ++i) {
            uint8_t chunk = static_cast<uint8_t>((er >> (42 - 6 * i)) & 0x3F);
            uint8_t row = static_cast<uint8_t>(((chunk & 0x20) >> 4) | (chunk & 0x01));
            uint8_t col = static_cast<uint8_t>((chunk >> 1) & 0x0F);
            s_out = (s_out << 4) | kSbox[i][row * 16 + col];
        }
        uint32_t f = static_cast<uint32_t>(Permute(s_out, kP, 32, 32));
        uint32_t next_r = l ^ f;
        l = r;
        r = next_r;
    }

    uint64_t rl = (uint64_t(r) << 32) | uint64_t(l);
    StoreBe64(Permute(rl, kFP, 64, 64), out);
}

void DeriveAuthResponse(
    uint32_t usb_id,
    const uint8_t session_std_key[8],
    uint8_t out_resp8[8],
    uint8_t out_auth_std_key[8]
) {
    uint32_t r = (usb_id >> 7) | (usb_id << 25);
    uint32_t nr = ~r;

    uint32_t esi = uint32_t(kKeyTable[r & 0xFF])
                 | (uint32_t(kKeyTable[(r >> 8) & 0xFF]) << 8)
                 | (uint32_t(kKeyTable[(r >> 16) & 0xFF]) << 16)
                 | (uint32_t(kKeyTable[(r >> 24) & 0xFF]) << 24);
    uint32_t edi = uint32_t(kKeyTable[nr & 0xFF])
                 | (uint32_t(kKeyTable[(nr >> 8) & 0xFF]) << 8)
                 | (uint32_t(kKeyTable[(nr >> 16) & 0xFF]) << 16)
                 | (uint32_t(kKeyTable[(nr >> 24) & 0xFF]) << 24);

    uint8_t auth_key[8];
    StoreLe32(esi, auth_key);
    StoreLe32(edi, auth_key + 4);
    if (out_auth_std_key != nullptr) {
        std::memcpy(out_auth_std_key, auth_key, 8);
    }

    DesSchedule ks = DesMakeSchedule(auth_key);
    DesCryptBlock(session_std_key, out_resp8, ks, false);
}

void DeriveAuthResponse(
    const uint8_t id4[4],
    bool big_endian,
    const uint8_t session_std_key[8],
    uint8_t out_resp8[8],
    uint8_t out_auth_std_key[8]
) {
    uint32_t usb_id = big_endian ? LoadBe32(id4) : LoadLe32(id4);
    DeriveAuthResponse(usb_id, session_std_key, out_resp8, out_auth_std_key);
}

void DecryptTsPacket(
    const uint8_t src[188],
    uint8_t dst[188],
    const DesSchedule& session_ks,
    bool bswap32
) {
    if (bswap32) {
        Bswap4(src, dst);
    } else if (src != dst) {
        std::memcpy(dst, src, 4);
    }

    for (int off = 4; off < 188; off += 8) {
        uint8_t in_blk[8];
        std::memcpy(in_blk, src + off + 4, 4);
        std::memcpy(in_blk + 4, src + off, 4);

        uint8_t dec[8];
        DesCryptBlock(in_blk, dec, session_ks, true);
        if (bswap32) {
            Bswap4(dec, dst + off);
            Bswap4(dec + 4, dst + off + 4);
        } else {
            std::memcpy(dst + off, dec, 8);
        }
    }
}

bool IsGvSc400OnesegPath(const std::wstring& path) {
    std::wstring lower = path;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return lower.find(L"usbstor#disk") != std::wstring::npos &&
           lower.find(L"&ven_i-o_data&prod_gv-sc400_oneseg") != std::wstring::npos;
}

} // namespace oneseg::iodata
