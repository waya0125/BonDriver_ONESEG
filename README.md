# BonDriver_ONESEG

USB ワンセグチューナーを Windows の TVTest・EDCB などで使うための BonDriver（`IBonDriver2`）です。  
メーカーの異なる機種を 1 つにまとめており、違いは各デバイスの制御部分だけで、出力されるのはいずれもスクランブルの無いワンセグ TS です。  
Linux の録画コマンド [reconeseg](https://github.com/waya0125/reconeseg) の調査と検証結果をもとに、WinUSB または Windows 標準の USB Mass Storage（SCSI パススルー）で機器を直接操作します（作りは [BonDriver_Dyna](https://github.com/waya0125/BonDriver_Dyna) などと同じ）。

## 対応機種

| 機種 | USB ID | Windows 側のドライバー | 状態 | 詳細・仕様（reconeseg） |
|---|---|---|---|---|
| KEIAN KDK-ONESEG-MINI/U2 | `187f:0201` | WinUSB（Zadig） | 実装済み（Windows 実機未確認、reconeseg は Linux 実機確認済み） | [KDK-ONESEG-MINI-U2.md](https://github.com/waya0125/reconeseg/blob/main/docs/KDK-ONESEG-MINI-U2.md) |
| I-O DATA GV-SC400（SEGCLIP） | `04bb:0525` | 標準 USB Mass Storage（Zadig 不要） | 実装済み（Windows 実機未確認、実機プロトコル確認済み） | [GV-SC400.md](https://github.com/waya0125/reconeseg/blob/main/docs/GV-SC400.md) |
| I-O DATA GV-SC200（SEGCLIP） | `04bb:051d` | WinUSB（Zadig） | 実装済み（Windows 実機未確認、reconeseg は Linux 実機確認済み） | [GV-SC200.md](https://github.com/waya0125/reconeseg/blob/main/docs/GV-SC200.md) |
| ヒロ・コーポレーション UOT-100 | `10c4:2030` | — | 制御の手順を調査中 | [UOT-100.md](https://github.com/waya0125/reconeseg/blob/main/docs/UOT-100.md) |

## 関連プロジェクト

- Linux の録画コマンド・機種別技術資料: [reconeseg](https://github.com/waya0125/reconeseg)
- 手元のチューナーの動作確認の一覧: [チューナー動作確認一覧](https://waya0125.github.io/tuners/)

## 必要なもの

- **KDK-ONESEG-MINI/U2・GV-SC200**: [Zadig](https://zadig.akeo.ie/)（WinUSB ドライバーの割り当てに使用）
- **KDK-ONESEG-MINI/U2 のみ**: Siano の ISDB-T 用ファームウェア `sms1xxx-hcw-55xxx-isdbt-02.fw`（70,472 バイト、`ISDBT 01.03.08.01`）。  
  [linux-firmware](https://gitlab.com/kernel-firmware/linux-firmware) に再配布可（`LICENCE.siano`）として収録されています（2026-11-28 時点で main ブランチにあり、SHA-256 は `6baf6e87f3f845ea7678d664cb03e83579f6e95517ac1ad00eaaf6792e99f37b`）。  
  **付属 CD のファームウェア（`isdbt_nova_12mhz_b0.inp`）は使えません。** 選局と復調はできても TS を出力しません。
- **GV-SC400**: 追加ドライバー（Zadig）・外部ファームウェアとも不要です。
- **GV-SC200**: 外部ファームウェアは不要です。

## 使い方

1. WinUSB を使う機種（KDK-ONESEG-MINI/U2 `187f:0201`、GV-SC200 `04bb:051d`）は、Zadig で **WinUSB** ドライバーを割り当てます。GV-SC400（`04bb:0525`）はそのまま使えます。
2. `BonDriver_ONESEG.dll` と `BonDriver_ONESEG.ini.sample` を TVTest・EDCB の BonDriver フォルダーに置き、ini は `BonDriver_ONESEG.ini` に名前を変えます。
3. KDK-ONESEG-MINI/U2 を使う場合は、同じフォルダーに `sms1xxx-hcw-55xxx-isdbt-02.fw` を置きます（`Firmware=` で場所を変えられます）。
4. チューニング空間は `UHF`（13〜62ch）の 1 つです。

KDK-ONESEG-MINI/U2 のファームウェアや GV-SC200 のセッション鍵（`0x51`）は、USB 通電中は機器側に保持されます。別のソフトを使った直後などは機器を抜き差ししてください。

## ini

| キー | 既定 | 内容 |
|---|---|---|
| `DeviceIndex` | `-1` | 使う機器の番号（列挙順、0 始まり）。`-1` は空いている最初の台 |
| `Firmware` | `sms1xxx-hcw-55xxx-isdbt-02.fw` | （Siano）ファームウェア。フォルダーを書かなければ DLL と同じフォルダー |
| `AllPids` | `1` | （Siano）チップの PID フィルターに「全部通す」（`0x2000`）を追加 |
| `LockTimeoutMs` | `3000` | 選局後に復調ロックを待つ上限（ミリ秒） |

`GetSignalLevel` は Siano では SNR（dB）、GV-SC400 / GV-SC200 では RSSI を 0〜30 相当へ換算した値を返します。

## ログ

[DebugView](https://learn.microsoft.com/sysinternals/downloads/debugview) などで `[BonDriver_ONESEG]` の行を見ると、開いた機器・選局したチャンネル・ロック状態を確認できます。

## 構成

- `src/vendors/IoDataSegclip.{hpp,cpp}`: I-O DATA SEGCLIP 共通ライブラリ（DES-ECB 鍵導出・188B TS 復号・デバイスパス判定）
- `src/TunerDevice.hpp`: 機種共通のチューナーインターフェース
- `src/SianoDevice.{hpp,cpp}` / `src/SianoProtocol.{hpp,cpp}`: Siano SMS1100（WinUSB）
- `src/devices/GvSc400Device.{hpp,cpp}`: I-O DATA GV-SC400（`IOCTL_SCSI_PASS_THROUGH_DIRECT`）
- `src/devices/GvSc200Device.{hpp,cpp}`: I-O DATA GV-SC200（WinUSB Bulk I2C）
- `src/WinUsbDevice.{hpp,cpp}` / `src/BonDriver.{hpp,cpp}`: WinUSB ラッパー・`IBonDriver2` 実装

## ビルド

Visual Studio（CMake）:

```bat
cmake -S . -B build -A x64
cmake --build build --config Release
```

Linux から MinGW でクロスビルド（x64・x86。ローカルに無ければ Docker を使用）:

```bash
scripts/build-win.sh
```

`WinUsb_QueryPipeEx` は Windows 8.1 以降のみのため `GetProcAddress` で解決しています（Windows 7 でも読み込み可能）。

`tests/test_core.cpp`（Siano プロトコル・TS アライナー・I-O DATA DES 鍵導出・復号）は Linux でも実行できます。

```bash
cmake -S . -B build-test && cmake --build build-test && ctest --test-dir build-test
```

## ライセンス

MIT（[LICENSE](LICENSE)）。`include/IBonDriver*.h` は BonDriver の公開インターフェースです。  
Siano の手順と値は Linux の `drivers/media/common/siano`・`drivers/media/usb/siano`（GPL-2.0）を読んで調べたもので、コードは書き下ろしです。  
メーカーのドライバー・ファームウェアは、このリポジトリに含みません。
