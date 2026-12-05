// SPDX-License-Identifier: MIT
// Copyright (c) 2026 waya0125
#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace oneseg::iodata {

struct DesSchedule {
    std::array<uint64_t, 16> subkeys{};
};

// Standard FIPS 46-3 DES
DesSchedule DesMakeSchedule(const uint8_t key[8]);
void DesCryptBlock(const uint8_t in[8], uint8_t out[8], const DesSchedule& ks, bool decrypt);

// Default session key used by I-O DATA OneSegPc.exe (GV-SC200 / GV-SC400):
// arg1 = 0x00000010, arg2 = 0x00000000 (standard DES byte order: 00 00 00 00 10 00 00 00)
constexpr std::array<uint8_t, 8> kDefaultSessionStdKey = {
    0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00
};

// Derive 8-byte encrypted session key response from 32-bit device USB-ID.
void DeriveAuthResponse(
    uint32_t usb_id,
    const uint8_t session_std_key[8],
    uint8_t out_resp8[8],
    uint8_t out_auth_std_key[8] = nullptr
);

// Convenience overload taking raw 4-byte ID from command 0x50.
// GV-SC400 returns little-endian bytes (big_endian = false).
// GV-SC200 returns big-endian bytes (big_endian = true).
void DeriveAuthResponse(
    const uint8_t id4[4],
    bool big_endian,
    const uint8_t session_std_key[8],
    uint8_t out_resp8[8],
    uint8_t out_auth_std_key[8] = nullptr
);

// Decrypt one 188-byte TS packet in-place or into dst (src and dst may alias).
// - bswap32 = true  (GV-SC400): src[3] == 0x47; byte-swaps 4-byte TS header and each 4-byte decrypted word.
// - bswap32 = false (GV-SC200): src[0] == 0x47; header and decrypted payload require no 32-bit byte-swap.
void DecryptTsPacket(
    const uint8_t src[188],
    uint8_t dst[188],
    const DesSchedule& session_ks,
    bool bswap32
);

// Case-insensitive match for GV-SC400 Oneseg USB Mass Storage disk interface path.
bool IsGvSc400OnesegPath(const std::wstring& path);

} // namespace oneseg::iodata
