// SPDX-License-Identifier: MIT
// Copyright (c) 2026 waya0125
#pragma once

#ifdef _WIN32

#include "IBonDriver2.h"
#include "SianoDevice.hpp"
#include "SianoProtocol.hpp"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace oneseg {

// ini の DeviceIndex を読む（負なら -1＝空いているもの）
int ParseDeviceIndex(const wchar_t* s, int def);

struct Config {
    int device_index = -1;
    std::wstring firmware_path; // 空なら DLL と同じフォルダーの sms1xxx-hcw-55xxx-isdbt-02.fw
    bool all_pids = true;
    uint32_t lock_timeout_ms = 3000;
};

class BonDriverOneSeg : public IBonDriver2 {
public:
    explicit BonDriverOneSeg(HMODULE module);
    ~BonDriverOneSeg();

    // IBonDriver
    const BOOL OpenTuner(void) override;
    void CloseTuner(void) override;
    const BOOL SetChannel(const BYTE bCh) override;
    const float GetSignalLevel(void) override;
    const DWORD WaitTsStream(const DWORD dwTimeOut = 0) override;
    const DWORD GetReadyCount(void) override;
    const BOOL GetTsStream(BYTE* pDst, DWORD* pdwSize, DWORD* pdwRemain) override;
    const BOOL GetTsStream(BYTE** ppDst, DWORD* pdwSize, DWORD* pdwRemain) override;
    void PurgeTsStream(void) override;

    // IBonDriver2
    LPCTSTR GetTunerName(void) override;
    const BOOL IsTunerOpening(void) override;
    LPCTSTR EnumTuningSpace(const DWORD dwSpace) override;
    LPCTSTR EnumChannelName(const DWORD dwSpace, const DWORD dwChannel) override;
    const BOOL SetChannel(const DWORD dwSpace, const DWORD dwChannel) override;
    const DWORD GetCurSpace(void) override;
    const DWORD GetCurChannel(void) override;
    void Release(void) override;

private:
    void LoadIni(HMODULE module);
    bool OpenDevice(const std::wstring& path);
    void OnTs(const uint8_t* data, size_t len);

    Config cfg_;
    SianoDevice dev_;
    bool is_open_ = false;
    bool pid_added_ = false;

    DWORD cur_space_ = 0;
    DWORD cur_channel_ = 0;
    std::wstring tuner_name_ = L"BonDriver_ONESEG";
    std::wstring channel_name_buf_;

    // 受信のスレッドだけが触る
    TsAligner aligner_;
    std::chrono::steady_clock::time_point accept_after_{};

    static constexpr size_t kMaxQueueChunks = 512;
    std::mutex queue_mu_;
    std::condition_variable queue_cv_;
    std::deque<std::vector<uint8_t>> queue_;
    std::vector<uint8_t> last_out_;
};

} // namespace oneseg

#endif // _WIN32
