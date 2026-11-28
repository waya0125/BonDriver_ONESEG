// SPDX-License-Identifier: MIT
// Copyright (c) 2026 waya0125
#ifdef _WIN32

#include "SianoDevice.hpp"

#include "Log.hpp"

#include <chrono>
#include <thread>

namespace oneseg {

namespace {
constexpr uint8_t kEpIn = 0x81;
constexpr uint8_t kEpOut = 0x02;
// smsusb と同じく 1 転送 8 KiB を 10 個
constexpr size_t kUrbSize = 0x2000;
constexpr size_t kUrbCount = 10;
constexpr uint32_t kReplyTimeoutMs = 3000;
constexpr size_t kMaxReplies = 64;

bool ReadFileAll(const std::wstring& path, std::vector<uint8_t>& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(h, &size) && size.QuadPart > 0 && size.QuadPart < (16 << 20);
    if (ok) {
        out.resize(static_cast<size_t>(size.QuadPart));
        DWORD got = 0;
        ok = ReadFile(h, out.data(), static_cast<DWORD>(out.size()), &got, nullptr) && got == out.size();
    }
    CloseHandle(h);
    return ok;
}
} // namespace

bool SianoDevice::Open(const std::wstring& path) {
    Close();
    std::string err;
    if (!usb_.Open(path, &err)) {
        Log("open failed: %s", err.c_str());
        return false;
    }
    WinUsbDevice::PipeInfo pi;
    if (usb_.QueryPipeInfo(kEpIn, pi) && pi.max_packet_size > siano::kHeaderSize) {
        alignment_ = pi.max_packet_size - siano::kHeaderSize;
    }
    uint8_t speed = 0;
    usb_.QueryDeviceSpeed(speed);
    Log("opened: speed=%u maxpacket(EP1)=%u", speed, static_cast<unsigned>(pi.max_packet_size));
    {
        std::lock_guard<std::mutex> lk(reply_mu_);
        replies_.clear();
    }
    if (!usb_.StartAsyncStream(kEpIn, kUrbCount, kUrbSize, [this](const uint8_t* d, size_t n) { OnChunk(d, n); })) {
        Log("StartAsyncStream failed");
        usb_.Close();
        return false;
    }
    return true;
}

void SianoDevice::Close() {
    SetTsCallback(nullptr);
    usb_.Close();
}

void SianoDevice::SetTsCallback(TsCallback cb) {
    std::lock_guard<std::mutex> lk(ts_mu_);
    ts_cb_ = std::move(cb);
}

void SianoDevice::OnChunk(const uint8_t* data, size_t len) {
    siano::Message m;
    if (!siano::ParseMessage(data, len, alignment_, m)) return;
    if (m.type == siano::kDvbtBdaData) {
        std::lock_guard<std::mutex> lk(ts_mu_);
        if (ts_cb_ && m.payload_len > 0) ts_cb_(m.payload, m.payload_len);
        return;
    }
    std::lock_guard<std::mutex> lk(reply_mu_);
    if (replies_.size() >= kMaxReplies) replies_.pop_front();
    replies_.push_back(Reply{m.type, std::vector<uint8_t>(m.payload, m.payload + m.payload_len)});
    reply_cv_.notify_all();
}

bool SianoDevice::Send(const std::vector<uint8_t>& msg) {
    size_t written = 0;
    return usb_.BulkWrite(kEpOut, msg.data(), msg.size(), 1000, &written) && written == msg.size();
}

bool SianoDevice::Request(const std::vector<uint8_t>& msg, uint16_t want, uint32_t timeout_ms,
                          std::vector<uint8_t>* payload) {
    std::lock_guard<std::mutex> req(req_mu_);
    {
        std::lock_guard<std::mutex> lk(reply_mu_);
        replies_.clear();
    }
    if (!Send(msg)) {
        Log("send %u failed", static_cast<unsigned>(msg[0] | (msg[1] << 8)));
        return false;
    }
    std::unique_lock<std::mutex> lk(reply_mu_);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    for (;;) {
        while (!replies_.empty()) {
            Reply r = std::move(replies_.front());
            replies_.pop_front();
            if (r.type == want) {
                if (payload) *payload = std::move(r.payload);
                return true;
            }
        }
        if (reply_cv_.wait_until(lk, deadline) == std::cv_status::timeout && replies_.empty()) {
            Log("reply %u timed out", static_cast<unsigned>(want));
            return false;
        }
    }
}

bool SianoDevice::ReadVersion(siano::Version& v) {
    std::vector<uint8_t> p;
    if (!Request(siano::Encode(siano::kGetVersionExReq, 0), siano::kGetVersionExRes, kReplyTimeoutMs, &p)) return false;
    if (!siano::ParseVersion(p.data(), p.size(), v)) return false;
    Log("version: chip %#06x step %u, firmware %u (protocols %#04x), rom %u.%u \"%s\"",
        v.chip_model, v.step, v.firmware_id, v.supported_protocols, v.rom_major, v.rom_minor, v.label.c_str());
    return true;
}

bool SianoDevice::Download(const siano::Firmware& fw) {
    Log("firmware %u bytes to %#x", fw.length, fw.start);
    for (const auto& msg : fw.DownloadMessages()) {
        if (!Request(msg, siano::kDataDownloadRes, kReplyTimeoutMs)) return false;
    }
    std::vector<uint8_t> p;
    if (!Request(siano::Encode(siano::kDataValidityReq, 0, {fw.start, fw.length, 0}), siano::kDataValidityRes,
                 kReplyTimeoutMs, &p)) {
        return false;
    }
    // 入口・優先度 6・スタック 0x200・引数 0・タスク 4（smscore と同じ）
    if (!Request(siano::Encode(siano::kSwDownloadTriggerReq, 0, {fw.start, 6, 0x200, 0, 4}),
                 siano::kSwDownloadTriggerRes, kReplyTimeoutMs)) {
        return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    return true;
}

bool SianoDevice::Init(const std::wstring& firmware_path) {
    siano::Version v;
    if (!ReadVersion(v)) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        if (!ReadVersion(v)) return false;
    }
    if (v.Rom()) {
        std::vector<uint8_t> data;
        if (!ReadFileAll(firmware_path, data)) {
            Log("cannot read firmware: %ls", firmware_path.c_str());
            return false;
        }
        siano::Firmware fw;
        std::string err;
        if (!siano::ParseFirmware(data, fw, &err)) {
            Log("bad firmware %ls: %s", firmware_path.c_str(), err.c_str());
            return false;
        }
        if (!Download(fw)) {
            Log("firmware download failed");
            return false;
        }
        if (!ReadVersion(v) || v.Rom()) {
            Log("firmware did not start");
            return false;
        }
    }
    if (v.label.find("AES") != std::string::npos) {
        Log("the bundled-CD firmware (AES) is running: it tunes but never outputs TS. "
            "Replug the tuner and use sms1xxx-hcw-55xxx-isdbt-02.fw");
    }
    if (!v.Supports(siano::kModeIsdbtBda) && !v.Supports(siano::kModeIsdbt)) {
        Log("non ISDB-T firmware (mode %u) is running: replug the tuner", v.firmware_id);
        return false;
    }
    version_ = v;
    const uint32_t mode = v.Supports(siano::kModeIsdbtBda) ? siano::kModeIsdbtBda : siano::kModeIsdbt;
    return Request(siano::Encode(siano::kInitDeviceReq, 0, {mode}), siano::kInitDeviceRes, kReplyTimeoutMs);
}

bool SianoDevice::Tune(uint32_t frequency_hz) {
    Log("tune %u Hz", frequency_hz);
    return Request(siano::Encode(siano::kIsdbtTuneReq, siano::kBdaControlMsgId,
                                 {frequency_hz, siano::kBwIsdbt1Seg, siano::kCrystalHz, 0}),
                   siano::kIsdbtTuneRes, kReplyTimeoutMs);
}

void SianoDevice::AddPid(uint16_t pid) {
    // 返事は来ない（smsbda.sys も待たない）
    std::lock_guard<std::mutex> req(req_mu_);
    Send(siano::Encode(siano::kAddPidFilterReq, siano::kBdaControlMsgId, {pid}));
}

void SianoDevice::RemovePid(uint16_t pid) {
    std::lock_guard<std::mutex> req(req_mu_);
    Send(siano::Encode(siano::kRemovePidFilterReq, siano::kBdaControlMsgId, {pid}));
}

bool SianoDevice::GetStats(siano::Stats& out) {
    // ISDB-T のファームは GET_STATISTICS_EX に正しく答える（GET_STATISTICS の返事は RF 以外 0 だった）
    std::vector<uint8_t> p;
    if (Request(siano::Encode(siano::kGetStatisticsExReq, siano::kBdaControlMsgId), siano::kGetStatisticsExRes, 1000,
                &p) &&
        p.size() > 4) {
        return siano::ParseStats(p.data() + 4, p.size() - 4, out);
    }
    if (!Request(siano::Encode(siano::kGetStatisticsReq, siano::kBdaControlMsgId), siano::kGetStatisticsRes,
                 kReplyTimeoutMs, &p)) {
        return false;
    }
    return siano::ParseStats(p.data(), p.size(), out);
}

} // namespace oneseg

#endif // _WIN32
