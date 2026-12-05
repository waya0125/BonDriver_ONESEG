// SPDX-License-Identifier: MIT
// Copyright (c) 2026 waya0125
#ifdef _WIN32

#include "devices/GvSc200Device.hpp"

#include "Log.hpp"

#include <cstring>

namespace oneseg {

namespace {

constexpr uint8_t kDemodInit52[52] = {
    0x04, 0x08, 0x05, 0x01, 0x06, 0x70, 0x08, 0x2d,
    0x09, 0x12, 0x14, 0x22, 0x15, 0xf8, 0x19, 0xbb,
    0x40, 0x0f, 0x43, 0xf8, 0x47, 0x58, 0x4d, 0x0c,
    0xa1, 0x40, 0xa5, 0x4c, 0xac, 0x01, 0xad, 0x80,
    0xae, 0x43, 0xaf, 0x03, 0xb0, 0x22, 0xb9, 0xd9,
    0xbd, 0xe9, 0xbe, 0xe0, 0xc0, 0x1c, 0xc4, 0x20,
    0xc5, 0x04, 0xca, 0x33,
};

constexpr uint8_t kTunerInit[8][2] = {
    {0x00, 0x10}, {0x01, 0x01}, {0x02, 0xD9}, {0x03, 0x17},
    {0x04, 0x09}, {0x05, 0x38}, {0x06, 0x33}, {0x07, 0xD0},
};

} // namespace

bool GvSc200Device::Open(const std::wstring& path) {
    return usb_.Open(path);
}

bool GvSc200Device::WriteCmd(const uint8_t* data, size_t len) {
    size_t written = 0;
    return usb_.BulkWrite(kEpCmdOut, data, len, 1000, &written) && written == len;
}

bool GvSc200Device::I2cWrite1(uint8_t addr, uint8_t reg, uint8_t val) {
    const uint8_t pkt[5] = {0x12, addr, 0x02, reg, val};
    return WriteCmd(pkt, sizeof(pkt));
}

bool GvSc200Device::I2cWriteMulti(uint8_t addr, const uint8_t* data, size_t len) {
    if (len > 60) return false;
    uint8_t pkt[64]{};
    pkt[0] = 0x12;
    pkt[1] = addr;
    pkt[2] = static_cast<uint8_t>(len);
    std::memcpy(pkt + 3, data, len);
    return WriteCmd(pkt, 3 + len);
}

bool GvSc200Device::I2cRead1(uint8_t addr, uint8_t reg, uint8_t& out_val) {
    const uint8_t cmd[4] = {0x10, addr, 0x01, reg};
    if (!WriteCmd(cmd, sizeof(cmd))) return false;
    uint8_t buf[64]{};
    size_t got = 0;
    if (!usb_.BulkRead(kEpCmdIn, buf, sizeof(buf), 1000, &got) || got < 1) return false;
    out_val = buf[0];
    return true;
}

bool GvSc200Device::TunerWrite(uint8_t reg, uint8_t val) {
    const uint8_t pkt[8] = {0x13, kDemodAddr, kTunerAddr, 0x04, 0x02, 0x01, reg, val};
    return WriteCmd(pkt, sizeof(pkt));
}

bool GvSc200Device::Init(const std::wstring&) {
    std::lock_guard<std::mutex> lk(cmd_mu_);

    const uint8_t cmd50[1] = {0x50};
    if (!WriteCmd(cmd50, sizeof(cmd50))) return false;
    uint8_t buf[64]{};
    size_t got = 0;
    if (!usb_.BulkRead(kEpCmdIn, buf, sizeof(buf), 1000, &got) || got < 4) return false;

    uint8_t resp8[8]{};
    bondriver_common::iodata::DeriveAuthResponse(buf, /*big_endian=*/true, bondriver_common::iodata::kDefaultSessionStdKey.data(), resp8);
    session_ks_ = bondriver_common::iodata::DesMakeSchedule(bondriver_common::iodata::kDefaultSessionStdKey.data());

    uint8_t cmd51[9];
    cmd51[0] = 0x51;
    std::memcpy(cmd51 + 1, resp8, 8);
    if (!WriteCmd(cmd51, sizeof(cmd51))) return false;

    if (!I2cWrite1(kDemodAddr, 0x01, 0x01)) return false;
    if (!I2cWrite1(kDemodAddr, 0x02, 0x02)) return false;
    if (!I2cWriteMulti(kDemodAddr, kDemodInit52, sizeof(kDemodInit52))) return false;
    if (!I2cWrite1(kDemodAddr, 0x01, 0x02)) return false;

    Sleep(5);
    for (const auto& kv : kTunerInit) {
        if (!TunerWrite(kv[0], kv[1])) return false;
    }

    rx_rem_.clear();
    return usb_.StartAsyncStream(kEpTsIn, 8, 3008, [this](const uint8_t* d, size_t n) { OnRawTs(d, n); });
}

bool GvSc200Device::Tune(int ch, uint32_t lock_timeout_ms, bool) {
    if (ch < 13 || ch > 62) return false;
    std::lock_guard<std::mutex> lk(cmd_mu_);

    const uint16_t pll = static_cast<uint16_t>(0x33D0 + (ch - 13) * 0xA8);
    if (!TunerWrite(0x06, static_cast<uint8_t>(pll >> 8))) return false;
    if (!TunerWrite(0x07, static_cast<uint8_t>(pll & 0xFF))) return false;
    Sleep(10);
    if (!I2cWrite1(kDemodAddr, 0x01, 0x02)) return false;

    int tries = static_cast<int>(lock_timeout_ms / 50);
    if (tries < 1) tries = 1;
    uint8_t st = 0;
    for (int i = 0; i < tries; ++i) {
        Sleep(50);
        if (I2cRead1(kDemodAddr, 0x32, st) && st == 0x0A) break;
    }
    uint8_t lv = 0;
    I2cRead1(kDemodAddr, 0x36, lv);
    Log("gvsc200 ch %d: reg0x32=0x%02x reg0x36=0x%02x", ch, st, lv);
    return true;
}

void GvSc200Device::SetTsCallback(TsCallback cb) {
    std::lock_guard<std::mutex> lk(cb_mu_);
    ts_cb_ = std::move(cb);
    if (!ts_cb_) rx_rem_.clear();
}

void GvSc200Device::OnRawTs(const uint8_t* data, size_t len) {
    TsCallback cb;
    {
        std::lock_guard<std::mutex> lk(cb_mu_);
        cb = ts_cb_;
    }
    if (!cb || len == 0) return;

    rx_rem_.insert(rx_rem_.end(), data, data + len);
    std::vector<uint8_t> out;
    out.reserve(rx_rem_.size());

    size_t i = 0;
    const size_t total = rx_rem_.size();
    while (i + 188 <= total) {
        if (rx_rem_[i] != 0x47) {
            ++i;
            continue;
        }
        if (i + 188 < total && rx_rem_[i + 188] != 0x47) {
            ++i;
            continue;
        }
        size_t pos = out.size();
        out.resize(pos + 188);
        bondriver_common::iodata::DecryptTsPacket(rx_rem_.data() + i, out.data() + pos, session_ks_, /*bswap32=*/false);
        i += 188;
    }
    if (i > 0) {
        rx_rem_.erase(rx_rem_.begin(), rx_rem_.begin() + static_cast<std::ptrdiff_t>(i));
    }
    if (!out.empty()) {
        cb(out.data(), out.size());
    }
}

float GvSc200Device::GetSignalLevel() {
    std::lock_guard<std::mutex> lk(cmd_mu_);
    uint8_t st = 0, lv = 0xFF;
    if (!I2cRead1(kDemodAddr, 0x32, st) || st != 0x0A) return 0.0f;
    if (!I2cRead1(kDemodAddr, 0x36, lv) || lv == 0xFF) return 0.0f;
    return (static_cast<float>(lv) / 254.0f) * 30.0f;
}

void GvSc200Device::Close() {
    SetTsCallback(nullptr);
    usb_.StopAsyncStream();
    if (usb_.IsOpen()) {
        std::lock_guard<std::mutex> lk(cmd_mu_);
        I2cWrite1(kDemodAddr, 0x01, 0x01);
    }
    usb_.Close();
}

} // namespace oneseg

#endif // _WIN32
