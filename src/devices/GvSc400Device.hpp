// SPDX-License-Identifier: MIT
// Copyright (c) 2026 waya0125
#pragma once

#ifdef _WIN32

#include "TunerDevice.hpp"
#include "bondriver_common/IoDataSegclip.hpp"

#include <windows.h>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace oneseg {

// I-O DATA GV-SC400（04bb:0525）を Windows 標準 USB Mass Storage 経由の
// IOCTL_SCSI_PASS_THROUGH_DIRECT（0xC0）で動かすデバイス実装（Zadig 不要）。
class GvSc400Device final : public TunerDevice {
public:
    ~GvSc400Device() override { Close(); }

    static std::vector<std::wstring> Enumerate();

    bool Open(const std::wstring& path) override;
    bool Init(const std::wstring& firmware_path) override;
    bool Tune(int ch, uint32_t lock_timeout_ms, bool all_pids) override;
    void SetTsCallback(TsCallback cb) override;
    float GetSignalLevel() override;
    void Close() override;

private:
    bool SendC0(
        uint8_t data_in,
        uint8_t sub,
        uint8_t cdb2,
        uint8_t cdb3,
        const uint8_t* extra,
        size_t extra_len,
        void* data_buf,
        uint32_t data_len
    );
    void StartReader();
    void StopReader();
    void ReaderLoop();

    HANDLE handle_ = INVALID_HANDLE_VALUE;
    HANDLE mutex_ = nullptr;
    bondriver_common::iodata::DesSchedule session_ks_{};

    std::mutex scsi_mu_;
    std::mutex cb_mu_;
    TsCallback ts_cb_;
    std::atomic<bool> streaming_{false};
    std::thread reader_thread_;
};

} // namespace oneseg

#endif // _WIN32
