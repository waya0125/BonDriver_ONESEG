// SPDX-License-Identifier: MIT
// Copyright (c) 2026 waya0125
#pragma once

#ifdef _WIN32

#include "TunerDevice.hpp"
#include "WinUsbDevice.hpp"
#include "bondriver_common/IoDataSegclip.hpp"

#include <mutex>
#include <string>
#include <vector>

namespace oneseg {

// I-O DATA GV-SC200（04bb:051d）を WinUSB で動かすデバイス実装。
class GvSc200Device final : public TunerDevice {
public:
    ~GvSc200Device() override { Close(); }

    bool Open(const std::wstring& path) override;
    bool Init(const std::wstring& firmware_path) override;
    bool Tune(int ch, uint32_t lock_timeout_ms, bool all_pids) override;
    void SetTsCallback(TsCallback cb) override;
    float GetSignalLevel() override;
    void Close() override;

private:
    static constexpr uint8_t kEpCmdOut = 0x01;
    static constexpr uint8_t kEpCmdIn  = 0x82;
    static constexpr uint8_t kEpTsIn   = 0x84;
    static constexpr uint8_t kDemodAddr = 0x77;
    static constexpr uint8_t kTunerAddr = 0x60;

    bool WriteCmd(const uint8_t* data, size_t len);
    bool I2cWrite1(uint8_t addr, uint8_t reg, uint8_t val);
    bool I2cWriteMulti(uint8_t addr, const uint8_t* data, size_t len);
    bool I2cRead1(uint8_t addr, uint8_t reg, uint8_t& out_val);
    bool TunerWrite(uint8_t reg, uint8_t val);
    void OnRawTs(const uint8_t* data, size_t len);

    WinUsbDevice usb_;
    bondriver_common::iodata::DesSchedule session_ks_{};
    std::mutex cmd_mu_;
    std::mutex cb_mu_;
    TsCallback ts_cb_;
    std::vector<uint8_t> rx_rem_;
};

} // namespace oneseg

#endif // _WIN32
