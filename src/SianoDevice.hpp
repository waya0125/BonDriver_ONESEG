// SPDX-License-Identifier: MIT
// Copyright (c) 2026 waya0125
#pragma once

#ifdef _WIN32

#include "SianoProtocol.hpp"
#include "WinUsbDevice.hpp"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace oneseg {

// Siano SMS1xxx を WinUSB で動かす。返事・知らせ・TS は全部 EP1 IN に 1 転送 1 メッセージで届くので、
// 受信は開いたときから回しっぱなしにして、TS とそれ以外に分ける。
class SianoDevice {
public:
    using TsCallback = std::function<void(const uint8_t* data, size_t len)>;

    ~SianoDevice() { Close(); }

    bool Open(const std::wstring& path);
    void Close();
    bool IsOpen() const { return usb_.IsOpen(); }

    // ファームが無ければ firmware_path のファームを送り、ISDB-T（BDA）のモードにする
    bool Init(const std::wstring& firmware_path);
    bool Tune(uint32_t frequency_hz);
    void AddPid(uint16_t pid);
    void RemovePid(uint16_t pid);
    bool GetStats(siano::Stats& out);

    // TS の受け取り先を決める（nullptr で止める）。受信のスレッドから呼ばれる
    void SetTsCallback(TsCallback cb);

    const siano::Version& Version() const { return version_; }

private:
    void OnChunk(const uint8_t* data, size_t len);
    bool Send(const std::vector<uint8_t>& msg);
    bool Request(const std::vector<uint8_t>& msg, uint16_t want, uint32_t timeout_ms,
                 std::vector<uint8_t>* payload = nullptr);
    bool ReadVersion(siano::Version& v);
    bool Download(const siano::Firmware& fw);

    WinUsbDevice usb_;
    size_t alignment_ = 504;
    siano::Version version_;

    std::mutex req_mu_; // 要求を 1 つずつにする

    struct Reply {
        uint16_t type;
        std::vector<uint8_t> payload;
    };
    std::mutex reply_mu_;
    std::condition_variable reply_cv_;
    std::deque<Reply> replies_;

    std::mutex ts_mu_;
    TsCallback ts_cb_;
};

} // namespace oneseg

#endif // _WIN32
