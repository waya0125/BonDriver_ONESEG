// SPDX-License-Identifier: MIT
// Copyright (c) 2026 waya0125
#include "SianoProtocol.hpp"

#include <algorithm>

namespace oneseg {
namespace siano {

namespace {

uint16_t Le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t Le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}
void Put16(uint8_t* p, uint16_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); }
void Put32(uint8_t* p, uint32_t v) {
    p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); p[2] = uint8_t(v >> 16); p[3] = uint8_t(v >> 24);
}

void PutHeader(std::vector<uint8_t>& b, uint16_t type, uint8_t src) {
    Put16(&b[0], type);
    b[2] = src;
    b[3] = kHifTask;
    Put16(&b[4], static_cast<uint16_t>(b.size()));
    Put16(&b[6], 0);
}

} // namespace

uint32_t Message::U32(size_t i) const {
    if (payload_len < 4 * (i + 1)) return 0;
    return Le32(payload + 4 * i);
}

std::vector<uint8_t> Encode(uint16_t type, uint8_t src, const std::vector<uint32_t>& data) {
    std::vector<uint8_t> b(kHeaderSize + 4 * data.size());
    PutHeader(b, type, src);
    for (size_t i = 0; i < data.size(); ++i) Put32(&b[kHeaderSize + 4 * i], data[i]);
    return b;
}

bool ParseMessage(const uint8_t* buf, size_t len, size_t alignment, Message& out) {
    if (len < kHeaderSize) return false;
    out.type = Le16(buf);
    out.src = buf[2];
    out.dst = buf[3];
    out.flags = Le16(buf + 6);
    const size_t length = Le16(buf + 4);
    if (length < kHeaderSize || length > len) return false;
    size_t offset = 0;
    if (alignment > 0 && (out.flags & kFlagSplit)) {
        offset = alignment + ((out.flags >> 8) & 3);
        if (offset + length > len) return false;
    }
    out.payload = buf + offset + kHeaderSize;
    out.payload_len = length - kHeaderSize;
    return true;
}

uint32_t Firmware::Sum() const {
    uint32_t sum = 0;
    for (size_t i = 0; i + 4 <= length && i + 4 <= payload.size(); i += 4) sum += Le32(&payload[i]);
    return sum;
}

std::vector<std::vector<uint8_t>> Firmware::DownloadMessages() const {
    std::vector<std::vector<uint8_t>> msgs;
    uint32_t addr = start;
    for (size_t pos = 0; pos < payload.size();) {
        const size_t n = std::min(kMaxPayload, payload.size() - pos);
        std::vector<uint8_t> b(kHeaderSize + 4 + n);
        PutHeader(b, kDataDownloadReq, 0);
        Put32(&b[kHeaderSize], addr);
        std::copy(payload.begin() + pos, payload.begin() + pos + n, b.begin() + kHeaderSize + 4);
        msgs.push_back(std::move(b));
        pos += n;
        addr += static_cast<uint32_t>(n);
    }
    return msgs;
}

bool ParseFirmware(const std::vector<uint8_t>& data, Firmware& out, std::string* err) {
    if (data.size() < 16) {
        if (err) *err = "firmware too short";
        return false;
    }
    out.checksum = Le32(&data[0]);
    out.length = Le32(&data[4]);
    out.start = Le32(&data[8]);
    out.payload.assign(data.begin() + 12, data.end());
    if (out.length == 0 || out.length > out.payload.size()) {
        if (err) *err = "firmware header length mismatch (not a Siano .inp?)";
        return false;
    }
    return true;
}

bool ParseVersion(const uint8_t* p, size_t len, Version& out) {
    if (len < 14) return false;
    out.chip_model = Le16(p);
    out.step = p[2];
    out.firmware_id = p[4];
    out.supported_protocols = p[5];
    out.rom_major = p[10];
    out.rom_minor = p[11];
    out.label.clear();
    for (size_t i = 14; i < len && i < 14 + 34 && p[i] != 0; ++i) out.label.push_back(static_cast<char>(p[i]));
    return true;
}

bool ParseStats(const uint8_t* p, size_t len, Stats& out) {
    if (len < 4 * 13) return false;
    out.rf_locked = Le32(p + 8) != 0;
    out.demod_locked = Le32(p + 12) != 0;
    out.snr = static_cast<int32_t>(Le32(p + 20));
    out.rssi = static_cast<int32_t>(Le32(p + 24));
    out.frequency = Le32(p + 36);
    return true;
}

} // namespace siano

std::vector<uint8_t> TsAligner::Feed(const uint8_t* data, size_t len) {
    constexpr size_t kPacket = 188;
    std::vector<uint8_t> buf;
    buf.swap(rest_);
    buf.insert(buf.end(), data, data + len);
    std::vector<uint8_t> out;
    out.reserve(buf.size());
    size_t i = 0;
    // 次のパケットの頭まで届いているものだけ確かめて出す（最後の 1 パケットは次の受信まで持っておく）
    while (i + kPacket < buf.size()) {
        if (buf[i] == 0x47 && buf[i + kPacket] == 0x47) {
            out.insert(out.end(), buf.begin() + i, buf.begin() + i + kPacket);
            i += kPacket;
            continue;
        }
        ++i;
        ++skipped_;
    }
    rest_.assign(buf.begin() + i, buf.end());
    return out;
}

} // namespace oneseg
