// SPDX-License-Identifier: MIT
// Copyright (c) 2026 waya0125
#pragma once

// Siano SMS1xxx（Nova など）のメッセージの組み立てと読み取り（OS に依存しない部分）。
// 手順と値は Linux の drivers/media/common/siano・drivers/media/usb/siano（GPL-2.0）を読んで調べたもので、
// コードは書き下ろし。Linux 版の reconeseg（github.com/waya0125/reconeseg）の internal/siano と同じ中身。

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace oneseg {
namespace siano {

// メッセージの種類（smscoreapi.h の MSG_SMS_*）
enum : uint16_t {
    kInitDeviceReq = 578,
    kInitDeviceRes = 579,
    kAddPidFilterReq = 601,
    kRemovePidFilterReq = 603,
    kGetStatisticsReq = 615,
    kGetStatisticsRes = 616,
    kGetStatisticsExReq = 653,
    kGetStatisticsExRes = 654,
    kDataDownloadReq = 660,
    kDataDownloadRes = 661,
    kDataValidityReq = 662,
    kDataValidityRes = 663,
    kSwDownloadTriggerReq = 664,
    kSwDownloadTriggerRes = 665,
    kGetVersionExReq = 668,
    kGetVersionExRes = 669,
    kDvbtBdaData = 693,
    kIsdbtTuneReq = 776,
    kIsdbtTuneRes = 777,
    kSignalDetectedInd = 827,
    kNoSignalInd = 828,
};

constexpr uint8_t kHifTask = 11;
constexpr uint8_t kBdaControlMsgId = 201;
constexpr int kModeIsdbt = 5;
constexpr int kModeIsdbtBda = 6;
constexpr uint32_t kBwIsdbt1Seg = 4;
constexpr uint32_t kCrystalHz = 12000000;
constexpr size_t kHeaderSize = 8;
constexpr uint16_t kFlagSplit = 4;
constexpr size_t kMaxPayload = 240;
constexpr uint16_t kAllPids = 0x2000;

// linux-firmware に再配布可として入っている ISDB-T のファーム（"ISDBT 01.03.08.01"）。
// KDK-ONESEG-MINI/U2 で TS が出たもの。付属 CD 版（"ISDBT 02.00.44AES"）は TS を出さなかった。
constexpr const wchar_t* kFirmwareName = L"sms1xxx-hcw-55xxx-isdbt-02.fw";

struct Message {
    uint16_t type = 0;
    uint8_t src = 0;
    uint8_t dst = 0;
    uint16_t flags = 0;
    const uint8_t* payload = nullptr;
    size_t payload_len = 0;

    uint32_t U32(size_t i) const;
};

// 送るメッセージを作る。data は 32 ビット値の並びとして中身に入る。
std::vector<uint8_t> Encode(uint16_t type, uint8_t src, const std::vector<uint32_t>& data = {});

// 1 転送ぶんの受信からメッセージを取り出す。alignment は IN の最大パケット長 - 8（smsusb と同じ）。
bool ParseMessage(const uint8_t* buf, size_t len, size_t alignment, Message& out);

struct Firmware {
    uint32_t checksum = 0;
    uint32_t length = 0;
    uint32_t start = 0;
    std::vector<uint8_t> payload;

    uint32_t Sum() const;
    std::vector<std::vector<uint8_t>> DownloadMessages() const;
};

bool ParseFirmware(const std::vector<uint8_t>& data, Firmware& out, std::string* err = nullptr);

struct Version {
    uint16_t chip_model = 0;
    uint8_t step = 0;
    uint8_t firmware_id = 0xff;
    uint8_t supported_protocols = 0;
    uint8_t rom_major = 0, rom_minor = 0;
    std::string label;

    bool Rom() const { return firmware_id == 0xff; }
    bool Supports(int mode) const {
        return !Rom() && (firmware_id == mode || (supported_protocols & (1u << mode)) != 0);
    }
};

bool ParseVersion(const uint8_t* p, size_t len, Version& out);

struct Stats {
    bool rf_locked = false;
    bool demod_locked = false;
    int32_t snr = 0;
    int32_t rssi = 0;
    uint32_t frequency = 0;
};

// sms_isdbt_stats(_ex) の頭の部分を読む（EX の返事なら、先頭 4 バイトの要求結果を除いて渡す）
bool ParseStats(const uint8_t* p, size_t len, Stats& out);

// UHF のチャンネルの中心周波数（Hz）。13ch が 473+1/7 MHz、1ch ごとに 6 MHz。
inline uint32_t UhfFrequency(int ch) {
    return static_cast<uint32_t>(473142857 + (ch - 13) * 6000000);
}

} // namespace siano

// 届いたデータを 188 バイトの TS パケットの境目にそろえる（パケットごとに次の同期バイトを確かめる）。
class TsAligner {
public:
    std::vector<uint8_t> Feed(const uint8_t* data, size_t len);
    void Reset() { rest_.clear(); skipped_ = 0; }
    uint64_t Skipped() const { return skipped_; }

private:
    std::vector<uint8_t> rest_;
    uint64_t skipped_ = 0;
};

} // namespace oneseg
