// SPDX-License-Identifier: MIT
// Copyright (c) 2026 waya0125
#ifdef _WIN32

#include "devices/GvSc400Device.hpp"

#include "Log.hpp"

#include <cstdio>
#include <cstring>
#include <cwctype>
#include <initguid.h>
#include <ntddscsi.h>
#include <setupapi.h>
#include <winioctl.h>

namespace oneseg {

namespace {

std::wstring MakeMutexName(const std::wstring& path) {
    uint64_t h = 14695981039346656037ULL;
    for (wchar_t c : path) {
        uint16_t lc = static_cast<uint16_t>(std::towlower(c));
        h ^= (lc & 0xFF);
        h *= 1099511628211ULL;
        h ^= (lc >> 8);
        h *= 1099511628211ULL;
    }
    wchar_t buf[64];
    swprintf(buf, 64, L"Local\\BonDriver_ONESEG_%016llx", static_cast<unsigned long long>(h));
    return buf;
}

} // namespace

std::vector<std::wstring> GvSc400Device::Enumerate() {
    std::vector<std::wstring> out;
    HDEVINFO devs = SetupDiGetClassDevsW(
        &GUID_DEVINTERFACE_DISK, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE
    );
    if (devs == INVALID_HANDLE_VALUE) return out;

    SP_DEVICE_INTERFACE_DATA if_data{};
    if_data.cbSize = sizeof(if_data);
    for (DWORD idx = 0; SetupDiEnumDeviceInterfaces(devs, nullptr, &GUID_DEVINTERFACE_DISK, idx, &if_data); ++idx) {
        DWORD req_size = 0;
        SetupDiGetDeviceInterfaceDetailW(devs, &if_data, nullptr, 0, &req_size, nullptr);
        if (req_size == 0) continue;
        std::vector<uint8_t> buf(req_size);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (SetupDiGetDeviceInterfaceDetailW(devs, &if_data, detail, req_size, nullptr, nullptr)) {
            std::wstring path(detail->DevicePath);
            if (bondriver_common::iodata::IsGvSc400OnesegPath(path)) {
                out.push_back(std::move(path));
            }
        }
    }
    SetupDiDestroyDeviceInfoList(devs);
    return out;
}

bool GvSc400Device::Open(const std::wstring& path) {
    Close();

    std::wstring mname = MakeMutexName(path);
    HANDLE mtx = CreateMutexW(nullptr, FALSE, mname.c_str());
    if (!mtx) return false;
    if (WaitForSingleObject(mtx, 0) != WAIT_OBJECT_0) {
        CloseHandle(mtx);
        return false;
    }

    HANDLE h = CreateFileW(
        path.c_str(),
        GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        OPEN_EXISTING,
        0,
        nullptr
    );
    if (h == INVALID_HANDLE_VALUE) {
        ReleaseMutex(mtx);
        CloseHandle(mtx);
        return false;
    }

    mutex_ = mtx;
    handle_ = h;
    return true;
}

bool GvSc400Device::SendC0(
    uint8_t data_in,
    uint8_t sub,
    uint8_t cdb2,
    uint8_t cdb3,
    const uint8_t* extra,
    size_t extra_len,
    void* data_buf,
    uint32_t data_len
) {
    if (handle_ == INVALID_HANDLE_VALUE) return false;

    SCSI_PASS_THROUGH_DIRECT sptd{};
    sptd.Length = sizeof(sptd);
    sptd.PathId = 0;
    sptd.TargetId = 1;
    sptd.Lun = 0;
    sptd.CdbLength = 16;
    sptd.SenseInfoLength = 0;
    sptd.DataIn = data_in;
    sptd.DataTransferLength = data_len;
    sptd.TimeOutValue = 2;
    sptd.DataBuffer = data_buf;
    sptd.SenseInfoOffset = 0;
    sptd.Cdb[0] = 0xC0;
    sptd.Cdb[1] = sub;
    sptd.Cdb[2] = cdb2;
    sptd.Cdb[3] = cdb3;
    if (extra && extra_len > 0) {
        size_t n = extra_len > 12 ? 12 : extra_len;
        std::memcpy(&sptd.Cdb[4], extra, n);
    }

    DWORD returned = 0;
    BOOL ok = DeviceIoControl(
        handle_, IOCTL_SCSI_PASS_THROUGH_DIRECT,
        &sptd, sizeof(sptd), &sptd, sizeof(sptd), &returned, nullptr
    );
    return ok != FALSE && sptd.ScsiStatus == 0;
}

bool GvSc400Device::Init(const std::wstring&) {
    std::lock_guard<std::mutex> lk(scsi_mu_);
    uint8_t chal[4]{};
    if (!SendC0(SCSI_IOCTL_DATA_IN, 0x50, 0, 0, nullptr, 0, chal, 4)) return false;

    uint8_t resp8[8]{};
    bondriver_common::iodata::DeriveAuthResponse(chal, /*big_endian=*/false, bondriver_common::iodata::kDefaultSessionStdKey.data(), resp8);
    session_ks_ = bondriver_common::iodata::DesMakeSchedule(bondriver_common::iodata::kDefaultSessionStdKey.data());

    if (!SendC0(SCSI_IOCTL_DATA_UNSPECIFIED, 0x27, 0, 0, resp8, sizeof(resp8), nullptr, 0)) return false;
    for (uint8_t sub : {uint8_t(0x21), uint8_t(0x22), uint8_t(0x20)}) {
        if (!SendC0(SCSI_IOCTL_DATA_UNSPECIFIED, sub, 0, 0, nullptr, 0, nullptr, 0)) return false;
    }
    return true;
}

bool GvSc400Device::Tune(int ch, uint32_t lock_timeout_ms, bool) {
    if (ch < 13 || ch > 62) return false;
    StopReader();
    {
        std::lock_guard<std::mutex> lk(scsi_mu_);
        if (!SendC0(SCSI_IOCTL_DATA_UNSPECIFIED, 0x23, 0, static_cast<uint8_t>(ch), nullptr, 0, nullptr, 0)) {
            return false;
        }
        Sleep(1);
        if (!SendC0(SCSI_IOCTL_DATA_UNSPECIFIED, 0x20, 0, 0, nullptr, 0, nullptr, 0)) {
            return false;
        }

        int tries = static_cast<int>(lock_timeout_ms / 50);
        if (tries < 1) tries = 1;
        uint8_t b2[2]{};
        for (int i = 0; i < tries; ++i) {
            Sleep(50);
            if (SendC0(SCSI_IOCTL_DATA_IN, 0x01, 0, 0, nullptr, 0, b2, 2) && b2[0] == 0x0A) break;
        }
        uint8_t lv[2]{0xFF, 0};
        SendC0(SCSI_IOCTL_DATA_IN, 0x02, 0, 0, nullptr, 0, lv, 2);
        Log("gvsc400 ch %d: status=0x%02x level=0x%02x", ch, b2[0], lv[0]);
    }
    StartReader();
    return true;
}

void GvSc400Device::SetTsCallback(TsCallback cb) {
    std::lock_guard<std::mutex> lk(cb_mu_);
    ts_cb_ = std::move(cb);
}

float GvSc400Device::GetSignalLevel() {
    std::lock_guard<std::mutex> lk(scsi_mu_);
    uint8_t st[2]{}, lv[2]{0xFF, 0};
    if (!SendC0(SCSI_IOCTL_DATA_IN, 0x01, 0, 0, nullptr, 0, st, 2) || st[0] != 0x0A) return 0.0f;
    if (!SendC0(SCSI_IOCTL_DATA_IN, 0x02, 0, 0, nullptr, 0, lv, 2) || lv[0] == 0xFF) return 0.0f;
    return (static_cast<float>(lv[0]) / 254.0f) * 30.0f;
}

void GvSc400Device::StartReader() {
    StopReader();
    streaming_.store(true);
    reader_thread_ = std::thread(&GvSc400Device::ReaderLoop, this);
}

void GvSc400Device::StopReader() {
    streaming_.store(false);
    if (reader_thread_.joinable()) {
        reader_thread_.join();
    }
}

void GvSc400Device::ReaderLoop() {
    uint8_t raw[3008];
    std::vector<uint8_t> dec;
    dec.reserve(sizeof(raw));

    while (streaming_.load()) {
        bool ok = false;
        {
            std::lock_guard<std::mutex> lk(scsi_mu_);
            ok = SendC0(SCSI_IOCTL_DATA_IN, 0x53, 0, 0, nullptr, 0, raw, sizeof(raw));
        }
        if (!ok) {
            Sleep(15);
            continue;
        }
        dec.clear();
        for (size_t off = 0; off + 188 <= sizeof(raw); off += 188) {
            if (raw[off + 3] != 0x47) continue;
            size_t pos = dec.size();
            dec.resize(pos + 188);
            bondriver_common::iodata::DecryptTsPacket(raw + off, dec.data() + pos, session_ks_, /*bswap32=*/true);
        }
        if (!dec.empty()) {
            TsCallback cb;
            {
                std::lock_guard<std::mutex> lk(cb_mu_);
                cb = ts_cb_;
            }
            if (cb) cb(dec.data(), dec.size());
        }
    }
}

void GvSc400Device::Close() {
    SetTsCallback(nullptr);
    StopReader();
    if (handle_ != INVALID_HANDLE_VALUE) {
        {
            std::lock_guard<std::mutex> lk(scsi_mu_);
            SendC0(SCSI_IOCTL_DATA_UNSPECIFIED, 0x42, 0, 1, nullptr, 0, nullptr, 0);
        }
        CloseHandle(handle_);
        handle_ = INVALID_HANDLE_VALUE;
    }
    if (mutex_ != nullptr) {
        ReleaseMutex(mutex_);
        CloseHandle(mutex_);
        mutex_ = nullptr;
    }
}

} // namespace oneseg

#endif // _WIN32
