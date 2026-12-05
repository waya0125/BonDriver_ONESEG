// SPDX-License-Identifier: MIT
// Copyright (c) 2026 waya0125
#include "SianoProtocol.hpp"
#include "bondriver_common/IoDataSegclip.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace oneseg;

namespace {

int g_fail = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            std::printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #c); \
            ++g_fail;                                                    \
        }                                                                \
    } while (0)

void TestEncode() {
    auto b = siano::Encode(siano::kIsdbtTuneReq, siano::kBdaControlMsgId, {473142857, 4, 12000000, 0});
    const uint8_t want[] = {0x08, 0x03, 201, 11, 24, 0, 0, 0, 0x49, 0x96, 0x33, 0x1c, 4, 0, 0, 0,
                            0x00, 0x1b, 0xb7, 0x00, 0, 0, 0, 0};
    CHECK(b.size() == sizeof(want));
    CHECK(std::memcmp(b.data(), want, sizeof(want)) == 0);
}

void TestParseSplit() {
    const size_t alignment = 504;
    std::vector<uint8_t> payload(188);
    for (size_t i = 0; i < payload.size(); ++i) payload[i] = uint8_t(i);
    std::vector<uint8_t> buf(alignment + 2 + 8 + payload.size());
    buf[0] = siano::kDvbtBdaData & 0xff;
    buf[1] = siano::kDvbtBdaData >> 8;
    const uint16_t len = uint16_t(8 + payload.size());
    buf[4] = uint8_t(len);
    buf[5] = uint8_t(len >> 8);
    const uint16_t flags = siano::kFlagSplit | (2 << 8);
    buf[6] = uint8_t(flags);
    buf[7] = uint8_t(flags >> 8);
    std::memcpy(&buf[alignment + 2 + 8], payload.data(), payload.size());
    siano::Message m;
    CHECK(siano::ParseMessage(buf.data(), buf.size(), alignment, m));
    CHECK(m.type == siano::kDvbtBdaData);
    CHECK(m.payload_len == payload.size());
    CHECK(std::memcmp(m.payload, payload.data(), payload.size()) == 0);
    CHECK(!siano::ParseMessage(buf.data(), buf.size() - 1, alignment, m));
}

void TestFirmware() {
    std::vector<uint8_t> data(12 + 500);
    data[4] = 500 & 0xff;
    data[5] = 500 >> 8;
    data[10] = 0x20; // start 0x200000
    for (size_t i = 0; i < 500; ++i) data[12 + i] = uint8_t(i);
    siano::Firmware fw;
    CHECK(siano::ParseFirmware(data, fw));
    auto msgs = fw.DownloadMessages();
    CHECK(msgs.size() == 3);
    std::vector<uint8_t> joined;
    for (size_t i = 0; i < msgs.size(); ++i) {
        siano::Message m;
        CHECK(siano::ParseMessage(msgs[i].data(), msgs[i].size(), 0, m));
        CHECK(m.type == siano::kDataDownloadReq);
        CHECK(m.U32(0) == 0x200000u + uint32_t(i * siano::kMaxPayload));
        joined.insert(joined.end(), m.payload + 4, m.payload + m.payload_len);
    }
    CHECK(joined == std::vector<uint8_t>(data.begin() + 12, data.end()));
    std::vector<uint8_t> bad(data.begin(), data.begin() + 100);
    CHECK(!siano::ParseFirmware(bad, fw));
}

void TestVersionStats() {
    std::vector<uint8_t> p = {0x02, 0x11, 1, 0, 0xff, 0, 0, 0, 0, 0, 2, 1, 0, 0, 'R', 'O', 'M', 0, 'x'};
    siano::Version v;
    CHECK(siano::ParseVersion(p.data(), p.size(), v));
    CHECK(v.Rom() && v.chip_model == 0x1102 && v.label == "ROM");
    v.firmware_id = 6;
    v.supported_protocols = 0x60;
    CHECK(v.Supports(6) && v.Supports(5) && !v.Supports(4));

    std::vector<uint8_t> s(4 * 17);
    s[8] = 1;
    s[12] = 1;
    s[20] = 25;
    s[24] = 0xdc; s[25] = 0xff; s[26] = 0xff; s[27] = 0xff; // -36
    siano::Stats st;
    CHECK(siano::ParseStats(s.data(), s.size(), st));
    CHECK(st.rf_locked && st.demod_locked && st.snr == 25 && st.rssi == -36);
}

std::vector<uint8_t> Packet(uint8_t n) {
    std::vector<uint8_t> p(188);
    p[0] = 0x47;
    p[3] = n;
    return p;
}

void TestAligner() {
    std::vector<uint8_t> s = {1, 2, 3};
    for (uint8_t i = 0; i < 4; ++i) {
        auto p = Packet(i);
        if (i == 1) p.resize(100); // 途中が欠けたパケット
        s.insert(s.end(), p.begin(), p.end());
    }
    TsAligner a;
    std::vector<uint8_t> out;
    for (size_t pos = 0; pos < s.size(); pos += 70) {
        const size_t n = std::min<size_t>(70, s.size() - pos);
        auto o = a.Feed(&s[pos], n);
        out.insert(out.end(), o.begin(), o.end());
    }
    // 最後のパケット（3 番）は次の受信まで持っておくので、出るのは 0 番と 2 番
    CHECK(out.size() == 2 * 188);
    for (size_t i = 0; i < out.size(); i += 188) CHECK(out[i] == 0x47);
    CHECK(out[3] == 0 && out[188 + 3] == 2);
    auto more = a.Feed(Packet(4).data(), 188);
    CHECK(more.size() == 188 && more[3] == 3);
}

void TestIoDataSegclip() {
    using namespace bondriver_common::iodata;

    // 1. GV-SC400 real capture: LE chal = e7 59 50 d7
    {
        const uint8_t chal[4] = {0xE7, 0x59, 0x50, 0xD7};
        const uint8_t want_auth[8] = {0x15, 0xB0, 0xB6, 0x81, 0x77, 0x48, 0x53, 0xCD};
        const uint8_t want_resp[8] = {0x7C, 0x23, 0x42, 0x5B, 0xC1, 0xD2, 0x83, 0x2A};
        uint8_t auth[8]{}, resp[8]{};
        DeriveAuthResponse(chal, false, kDefaultSessionStdKey.data(), resp, auth);
        CHECK(std::memcmp(auth, want_auth, 8) == 0);
        CHECK(std::memcmp(resp, want_resp, 8) == 0);
    }

    // 2. GV-SC200 BE/LE equivalence & round-trip decryption (bswap32 = false)
    {
        const uint8_t id_be[4] = {0xB2, 0xBF, 0x4C, 0x5D};
        const uint8_t id_le[4] = {0x5D, 0x4C, 0xBF, 0xB2};
        uint8_t r_be[8]{}, r_le[8]{};
        DeriveAuthResponse(id_be, true, kDefaultSessionStdKey.data(), r_be);
        DeriveAuthResponse(id_le, false, kDefaultSessionStdKey.data(), r_le);
        CHECK(std::memcmp(r_be, r_le, 8) == 0);

        auto ks = DesMakeSchedule(kDefaultSessionStdKey.data());
        uint8_t plain[188];
        plain[0] = 0x47; plain[1] = 0x1F; plain[2] = 0xFF; plain[3] = 0x10;
        for (int i = 4; i < 188; ++i) plain[i] = static_cast<uint8_t>(i);
        uint8_t enc[188];
        std::memcpy(enc, plain, 4);
        for (int off = 4; off < 188; off += 8) {
            uint8_t ct[8]{};
            DesCryptBlock(plain + off, ct, ks, false);
            std::memcpy(enc + off, ct + 4, 4);
            std::memcpy(enc + off + 4, ct, 4);
        }
        uint8_t dec[188]{};
        DecryptTsPacket(enc, dec, ks, false);
        CHECK(std::memcmp(dec, plain, 188) == 0);
    }

    // 3. GV-SC400 path matcher
    CHECK(IsGvSc400OnesegPath(L"\\\\?\\usbstor#disk&ven_i-o_data&prod_gv-sc400_oneseg&rev_0000#1234"));
    CHECK(!IsGvSc400OnesegPath(L"\\\\?\\usbstor#cdrom&ven_i-o_data&prod_gv-sc400_drive&rev_0000#1234"));
}

} // namespace

int main() {
    TestEncode();
    TestParseSplit();
    TestFirmware();
    TestVersionStats();
    TestAligner();
    TestIoDataSegclip();
    if (g_fail) {
        std::printf("%d check(s) failed\n", g_fail);
        return 1;
    }
    std::printf("all tests passed\n");
    return 0;
}
