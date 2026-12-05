// SPDX-License-Identifier: MIT
// Copyright (c) 2026 waya0125
#ifdef _WIN32

#include "BonDriver.hpp"

#include "Log.hpp"
#include "SianoDevice.hpp"
#include "WinUsbDevice.hpp"
#include "devices/GvSc200Device.hpp"
#include "devices/GvSc400Device.hpp"

#include <cstring>
#include <cwchar>
#include <thread>

namespace oneseg {

namespace {

constexpr DWORD kSpaceUHF = 0;
constexpr DWORD kUhfChannels = 50; // 13〜62ch

// 選局のあと TS を捨てる長さ（前のチャンネルの残りが数パケット混ざるため）
constexpr auto kStaleTs = std::chrono::milliseconds(300);

// SianoDevice を TunerDevice インターフェースへ適合させるアダプター
class SianoTunerAdapter final : public TunerDevice {
public:
    ~SianoTunerAdapter() override { Close(); }

    bool Open(const std::wstring& path) override { return dev_.Open(path); }
    bool Init(const std::wstring& firmware_path) override { return dev_.Init(firmware_path); }

    bool Tune(int ch, uint32_t lock_timeout_ms, bool all_pids) override {
        if (!dev_.Tune(siano::UhfFrequency(ch))) return false;
        if (all_pids && !pid_added_) {
            dev_.AddPid(siano::kAllPids);
            pid_added_ = true;
        }
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(lock_timeout_ms);
        for (;;) {
            siano::Stats st;
            if (dev_.GetStats(st)) {
                Log("ch %d: demod %d SNR %d dB RSSI %d dBm", ch, st.demod_locked ? 1 : 0, st.snr, st.rssi);
                if (st.demod_locked) break;
            }
            if (std::chrono::steady_clock::now() >= deadline) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
        return true;
    }

    void SetTsCallback(TsCallback cb) override { dev_.SetTsCallback(std::move(cb)); }

    float GetSignalLevel() override {
        siano::Stats st;
        return dev_.GetStats(st) ? static_cast<float>(st.snr) : 0.0f;
    }

    void Close() override {
        dev_.SetTsCallback(nullptr);
        if (pid_added_) {
            dev_.RemovePid(siano::kAllPids);
            pid_added_ = false;
        }
        dev_.Close();
    }

private:
    SianoDevice dev_;
    bool pid_added_ = false;
};

enum class DeviceKind { Siano, GvSc200, GvSc400 };

struct Candidate {
    DeviceKind kind;
    std::wstring path;
    const wchar_t* name;
};

std::unique_ptr<TunerDevice> CreateTuner(DeviceKind kind) {
    switch (kind) {
        case DeviceKind::Siano:   return std::make_unique<SianoTunerAdapter>();
        case DeviceKind::GvSc200: return std::make_unique<GvSc200Device>();
        case DeviceKind::GvSc400: return std::make_unique<GvSc400Device>();
    }
    return nullptr;
}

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

const BOOL BonDriverOneSeg::OpenTuner(void) {
    if (is_open_) return TRUE;

    std::vector<Candidate> found;
    for (auto& p : WinUsbDevice::Enumerate(0x187f, 0x0201)) {
        found.push_back({DeviceKind::Siano, std::move(p), L"BonDriver_ONESEG (KDK-ONESEG-MINI/U2)"});
    }
    for (auto& p : WinUsbDevice::Enumerate(0x04bb, 0x051d)) {
        found.push_back({DeviceKind::GvSc200, std::move(p), L"BonDriver_ONESEG (I-O DATA GV-SC200)"});
    }
    for (auto& p : GvSc400Device::Enumerate()) {
        found.push_back({DeviceKind::GvSc400, std::move(p), L"BonDriver_ONESEG (I-O DATA GV-SC400)"});
    }
    if (found.empty()) {
        Log("no tuner found");
        return FALSE;
    }

    auto try_open = [&](const Candidate& c) -> bool {
        auto d = CreateTuner(c.kind);
        if (!d || !d->Open(c.path)) return false;
        if (!d->Init(cfg_.firmware_path)) {
            d->Close();
            return false;
        }
        dev_ = std::move(d);
        tuner_name_ = c.name;
        return true;
    };

    bool ok = false;
    if (cfg_.device_index >= 0) {
        if (static_cast<size_t>(cfg_.device_index) < found.size()) {
            ok = try_open(found[cfg_.device_index]);
        } else {
            Log("DeviceIndex=%d but only %zu tuner(s) found", cfg_.device_index, found.size());
        }
    } else {
        for (size_t i = 0; i < found.size() && !ok; ++i) {
            if (try_open(found[i])) {
                ok = true;
                Log("using device %zu", i);
            }
        }
    }
    if (!ok) return FALSE;
    is_open_ = true;
    return TRUE;
}

void BonDriverOneSeg::CloseTuner(void) {
    if (!is_open_) return;
    if (dev_) {
        dev_->SetTsCallback(nullptr);
        dev_->Close();
        dev_.reset();
    }
    is_open_ = false;
    PurgeTsStream();
    queue_cv_.notify_all();
}

const BOOL BonDriverOneSeg::SetChannel(const BYTE bCh) {
    return SetChannel(kSpaceUHF, bCh);
}

const BOOL BonDriverOneSeg::SetChannel(const DWORD dwSpace, const DWORD dwChannel) {
    if (!is_open_ || !dev_ || dwSpace != kSpaceUHF || dwChannel >= kUhfChannels) return FALSE;
    const int ch = static_cast<int>(13 + dwChannel);

    dev_->SetTsCallback(nullptr);
    PurgeTsStream();
    aligner_.Reset();
    accept_after_ = std::chrono::steady_clock::now() + kStaleTs;
    dev_->SetTsCallback([this](const uint8_t* d, size_t n) { OnTs(d, n); });

    if (!dev_->Tune(ch, cfg_.lock_timeout_ms, cfg_.all_pids)) {
        return FALSE;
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
    if (!is_open_ || !dev_) return 0.0f;
    return dev_->GetSignalLevel();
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
