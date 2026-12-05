// SPDX-License-Identifier: MIT
// Copyright (c) 2026 waya0125
#pragma once

#ifdef _WIN32

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace oneseg {

// 1 台のワンセグチューナーを表す共通インターフェース。
// Siano（WinUSB）・I-O DATA GV-SC200（WinUSB）・I-O DATA GV-SC400（SCSI）を統一的に扱う。
class TunerDevice {
public:
    using TsCallback = std::function<void(const uint8_t* data, size_t len)>;

    virtual ~TunerDevice() = default;

    virtual bool Open(const std::wstring& path) = 0;
    virtual bool Init(const std::wstring& firmware_path) = 0;
    virtual bool Tune(int ch, uint32_t lock_timeout_ms, bool all_pids) = 0;
    virtual void SetTsCallback(TsCallback cb) = 0;
    virtual float GetSignalLevel() = 0;
    virtual void Close() = 0;
};

} // namespace oneseg

#endif // _WIN32
