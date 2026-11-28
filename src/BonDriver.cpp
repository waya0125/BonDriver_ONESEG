// SPDX-License-Identifier: MIT
// Copyright (c) 2026 waya0125
#ifdef _WIN32

#include "BonDriver.hpp"

#include "Log.hpp"

#include <cstring>
#include <cwchar>
#include <thread>

namespace oneseg {

namespace {

constexpr DWORD kSpaceUHF = 0;
constexpr DWORD kUhfChannels = 50; // 13〜62ch

// 選局のあと TS を捨てる長さ（前のチャンネルの残りが数パケット混ざるため）
constexpr auto kStaleTs = std::chrono::milliseconds(300);

struct Model {
    uint16_t vid, pid;
    const wchar_t* name;
};

// 今は Siano（KDK-ONESEG-MINI/U2）だけ。UOT-100（10c4:2030）・GV-SC200（04bb:051d）は制御の手順を調べている途中
const Model kModels[] = {
    {0x187f, 0x0201, L"BonDriver_ONESEG (KDK-ONESEG-MINI/U2)"},
};

std::wstring DirOf(const std::wstring& path) {
    const size_t p = path.find_last_of(L"\\/");
    return p == std::wstring::npos ? std::wstring() : path.substr(0, p + 1);
}

} // namespace

int ParseDeviceIndex(const wchar_t* s, int def) {
    if (s == nullptr) return def;
    while (*s == L' ' || *s == L'\t') ++s;
    if (*s == L'\0') return def;
    wchar_t* end = nullptr;
    const long v = std::wcstol(s, &end, 10);
    if (end == s) return def;
    if (v < 0) return -1;
    if (v > 255) return def;
    return static_cast<int>(v);
}

BonDriverOneSeg::BonDriverOneSeg(HMODULE module) {
    LoadIni(module);
}

BonDriverOneSeg::~BonDriverOneSeg() {
    CloseTuner();
}

void BonDriverOneSeg::LoadIni(HMODULE module) {
    wchar_t path[MAX_PATH]{};
    if (!GetModuleFileNameW(module, path, MAX_PATH)) {
        return;
    }
    std::wstring dll(path);
    std::wstring ini = dll;
    const size_t dot = ini.rfind(L'.');
    if (dot != std::wstring::npos) {
        ini.replace(dot, std::wstring::npos, L".ini");
    } else {
        ini += L".ini";
    }
    cfg_.firmware_path = DirOf(dll) + siano::kFirmwareName;

    wchar_t buf[MAX_PATH]{};
    GetPrivateProfileStringW(L"ONESEG", L"DeviceIndex", L"-1", buf, MAX_PATH, ini.c_str());
    cfg_.device_index = ParseDeviceIndex(buf, -1);
    buf[0] = 0;
    GetPrivateProfileStringW(L"ONESEG", L"Firmware", L"", buf, MAX_PATH, ini.c_str());
    if (buf[0] != 0) {
        std::wstring fw(buf);
        // フォルダーの無い名前は DLL と同じフォルダーにあるものとする
        cfg_.firmware_path = (fw.find_first_of(L"\\/:") == std::wstring::npos) ? DirOf(dll) + fw : fw;
    }
    cfg_.all_pids = GetPrivateProfileIntW(L"ONESEG", L"AllPids", 1, ini.c_str()) != 0;
    cfg_.lock_timeout_ms = static_cast<uint32_t>(GetPrivateProfileIntW(L"ONESEG", L"LockTimeoutMs", 3000, ini.c_str()));
}

bool BonDriverOneSeg::OpenDevice(const std::wstring& path) {
    if (!dev_.Open(path)) return false;
    if (!dev_.Init(cfg_.firmware_path)) {
        dev_.Close();
        return false;
    }
    return true;
}

const BOOL BonDriverOneSeg::OpenTuner(void) {
    if (is_open_) return TRUE;
    std::vector<std::pair<std::wstring, const Model*>> found;
    for (const auto& m : kModels) {
        for (auto& p : WinUsbDevice::Enumerate(m.vid, m.pid)) found.emplace_back(std::move(p), &m);
    }
    if (found.empty()) {
        Log("no tuner found (assign WinUSB with Zadig?)");
        return FALSE;
    }
    bool ok = false;
    if (cfg_.device_index >= 0) {
        if (static_cast<size_t>(cfg_.device_index) < found.size()) {
            ok = OpenDevice(found[cfg_.device_index].first);
            if (ok) tuner_name_ = found[cfg_.device_index].second->name;
        } else {
            Log("DeviceIndex=%d but only %zu tuner(s) found", cfg_.device_index, found.size());
        }
    } else {
        // 空いているもの（他のアプリが開いている機器は WinUsb の Open に失敗する）
        for (size_t i = 0; i < found.size() && !ok; ++i) {
            ok = OpenDevice(found[i].first);
            if (ok) {
                tuner_name_ = found[i].second->name;
                Log("using device %zu", i);
            }
        }
    }
    if (!ok) return FALSE;
    is_open_ = true;
    pid_added_ = false;
    return TRUE;
}

void BonDriverOneSeg::CloseTuner(void) {
    if (!is_open_) return;
    dev_.SetTsCallback(nullptr);
    if (pid_added_) dev_.RemovePid(siano::kAllPids);
    dev_.Close();
    is_open_ = false;
    PurgeTsStream();
    queue_cv_.notify_all();
}

const BOOL BonDriverOneSeg::SetChannel(const BYTE bCh) {
    return SetChannel(kSpaceUHF, bCh);
}

const BOOL BonDriverOneSeg::SetChannel(const DWORD dwSpace, const DWORD dwChannel) {
    if (!is_open_ || dwSpace != kSpaceUHF || dwChannel >= kUhfChannels) return FALSE;
    const int ch = static_cast<int>(13 + dwChannel);

    dev_.SetTsCallback(nullptr);
    PurgeTsStream();
    if (!dev_.Tune(siano::UhfFrequency(ch))) {
        return FALSE;
    }
    if (cfg_.all_pids && !pid_added_) {
        dev_.AddPid(siano::kAllPids);
        pid_added_ = true;
    }
    aligner_.Reset();
    accept_after_ = std::chrono::steady_clock::now() + kStaleTs;
    dev_.SetTsCallback([this](const uint8_t* d, size_t n) { OnTs(d, n); });

    // ロックを待つ（固まらなくても TRUE を返し、TS が来れば流す）
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(cfg_.lock_timeout_ms);
    for (;;) {
        siano::Stats st;
        if (dev_.GetStats(st)) {
            Log("ch %d: demod %d SNR %d dB RSSI %d dBm", ch, st.demod_locked ? 1 : 0, st.snr, st.rssi);
            if (st.demod_locked) break;
        }
        if (std::chrono::steady_clock::now() >= deadline) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }

    cur_space_ = dwSpace;
    cur_channel_ = dwChannel;
    return TRUE;
}

void BonDriverOneSeg::OnTs(const uint8_t* data, size_t len) {
    if (std::chrono::steady_clock::now() < accept_after_) return;
    auto packets = aligner_.Feed(data, len);
    if (packets.empty()) return;
    std::lock_guard<std::mutex> lk(queue_mu_);
    while (queue_.size() >= kMaxQueueChunks) queue_.pop_front();
    queue_.push_back(std::move(packets));
    queue_cv_.notify_one();
}

const float BonDriverOneSeg::GetSignalLevel(void) {
    if (!is_open_) return 0.0f;
    siano::Stats st;
    if (!dev_.GetStats(st)) return 0.0f;
    return static_cast<float>(st.snr);
}

const DWORD BonDriverOneSeg::WaitTsStream(const DWORD dwTimeOut) {
    std::unique_lock<std::mutex> lk(queue_mu_);
    if (!queue_.empty()) return WAIT_OBJECT_0;
    if (dwTimeOut == 0) return WAIT_TIMEOUT;
    if (dwTimeOut == INFINITE) {
        queue_cv_.wait(lk, [this]() { return !queue_.empty() || !is_open_; });
        return !queue_.empty() ? WAIT_OBJECT_0 : WAIT_ABANDONED;
    }
    const bool ready = queue_cv_.wait_for(lk, std::chrono::milliseconds(dwTimeOut),
                                          [this]() { return !queue_.empty() || !is_open_; });
    return (ready && !queue_.empty()) ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}

const DWORD BonDriverOneSeg::GetReadyCount(void) {
    std::lock_guard<std::mutex> lk(queue_mu_);
    return static_cast<DWORD>(queue_.size());
}

const BOOL BonDriverOneSeg::GetTsStream(BYTE* pDst, DWORD* pdwSize, DWORD* pdwRemain) {
    BYTE* src = nullptr;
    if (!GetTsStream(&src, pdwSize, pdwRemain)) return FALSE;
    if (*pdwSize > 0 && pDst != nullptr && src != nullptr) {
        std::memcpy(pDst, src, *pdwSize);
    }
    return TRUE;
}

const BOOL BonDriverOneSeg::GetTsStream(BYTE** ppDst, DWORD* pdwSize, DWORD* pdwRemain) {
    std::lock_guard<std::mutex> lk(queue_mu_);
    if (queue_.empty()) {
        if (pdwSize) *pdwSize = 0;
        if (pdwRemain) *pdwRemain = 0;
        return FALSE;
    }
    last_out_ = std::move(queue_.front());
    queue_.pop_front();
    if (ppDst) *ppDst = last_out_.data();
    if (pdwSize) *pdwSize = static_cast<DWORD>(last_out_.size());
    if (pdwRemain) *pdwRemain = static_cast<DWORD>(queue_.size());
    return TRUE;
}

void BonDriverOneSeg::PurgeTsStream(void) {
    std::lock_guard<std::mutex> lk(queue_mu_);
    queue_.clear();
}

LPCTSTR BonDriverOneSeg::GetTunerName(void) {
    return tuner_name_.c_str();
}

const BOOL BonDriverOneSeg::IsTunerOpening(void) {
    return is_open_ ? TRUE : FALSE;
}

LPCTSTR BonDriverOneSeg::EnumTuningSpace(const DWORD dwSpace) {
    return dwSpace == kSpaceUHF ? L"UHF" : nullptr;
}

LPCTSTR BonDriverOneSeg::EnumChannelName(const DWORD dwSpace, const DWORD dwChannel) {
    if (dwSpace != kSpaceUHF || dwChannel >= kUhfChannels) return nullptr;
    wchar_t buf[16];
    swprintf(buf, 16, L"%luch", static_cast<unsigned long>(13 + dwChannel));
    channel_name_buf_ = buf;
    return channel_name_buf_.c_str();
}

const DWORD BonDriverOneSeg::GetCurSpace(void) {
    return cur_space_;
}

const DWORD BonDriverOneSeg::GetCurChannel(void) {
    return cur_channel_;
}

void BonDriverOneSeg::Release(void) {
    delete this;
}

} // namespace oneseg

#endif // _WIN32
