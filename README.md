# BonDriver_ONESEG

USB ワンセグチューナーを TVTest・EDCB などで使うための BonDriver です。  
メーカーの違う機種を 1 つにまとめていて、違うのは制御の仕方だけです。出てくるのはどの機種もスクランブルの無いワンセグの TS です。  
Linux の録画コマンド [reconeseg](https://github.com/waya0125/reconeseg) の調査と検証結果をもとに、WinUSB で機器を直接操作します
（作りは [BonDriver_Dyna](https://github.com/waya0125/BonDriver_Dyna) などと同じ）。

## 対応機種

| 機器 | USB ID | 中身 | 状態 |
|---|---|---|---|
| KEIAN KDK-ONESEG-MINI/U2 | `187f:0201` | Siano SMS1100（Nova B1） | 実装済み。Windows の実機は未確認（同じ手順の reconeseg は Linux の実機で確認済み） |
| ヒロ・コーポレーション UOT-100 | `10c4:2030` | SEAGRAND 製（Silicon Labs C8051F 系 + USBXpress） | 制御の手順を調査中 |
| I-O DATA GV-SC200 | `04bb:051d` | 独自のバルク素通しドライバー | 制御の手順を調査中 |

## 必要なもの

- [Zadig](https://zadig.akeo.ie/)（WinUSB ドライバーの割り当てに使う）
- KDK-ONESEG-MINI/U2: Siano の ISDB-T 用ファーム `sms1xxx-hcw-55xxx-isdbt-02.fw`（70,472 バイト、`ISDBT 01.03.08.01`）。  
  [linux-firmware](https://gitlab.com/kernel-firmware/linux-firmware) に再配布可（`LICENCE.siano`）として入っています
  （2026-11-28 時点で main ブランチにあり、sha256 は `6baf6e87f3f845ea7678d664cb03e83579f6e95517ac1ad00eaaf6792e99f37b`）。  
  **付属 CD のファーム（`isdbt_nova_12mhz_b0.inp`）は使えません。** 選局と復調はできても TS を出しませんでした。

## 使い方

1. Zadig で KDK-ONESEG-MINI/U2（`187f:0201`）に **WinUSB** ドライバーを割り当てます（付属の BDA ドライバー `smsbda.sys` から置き換わります）。
2. `BonDriver_ONESEG.dll` と `BonDriver_ONESEG.ini.sample` を TVTest・EDCB の BonDriver のフォルダーに置き、ini は `BonDriver_ONESEG.ini` に名前を変えます。
3. 同じフォルダーに `sms1xxx-hcw-55xxx-isdbt-02.fw` を置きます（`Firmware=` で場所を変えられます）。
4. チューニング空間は `UHF`（13〜62ch）だけです。

ファームは機器の電源が入っている間は残ります。ほかのファーム（付属 CD 版など）が入ってしまったときは、機器を抜き差ししてください。

## ini

| キー | 既定 | 中身 |
|---|---|---|
| `DeviceIndex` | `-1` | 使う機器の番号（列挙順、0 から）。`-1` は空いているもの |
| `Firmware` | `sms1xxx-hcw-55xxx-isdbt-02.fw` | ファーム。フォルダーを書かなければ DLL と同じフォルダー |
| `AllPids` | `1` | チップの PID フィルターに「全部通す」（`0x2000`）を足す |
| `LockTimeoutMs` | `3000` | 選局後に復調のロックを待つ長さ |

`GetSignalLevel` は SNR（dB）を返します。

## ログ

[DebugView](https://learn.microsoft.com/sysinternals/downloads/debugview) などで `[BonDriver_ONESEG]` の行を見ると、
開いた機器の速度・EP1 の MaximumPacketSize、ファームの版、選局した周波数、ロックの状態（SNR・RSSI）を確認できます。

## ビルド

Visual Studio（CMake）:

```bat
cmake -S . -B build -A x64
cmake --build build --config Release
```

Linux から MinGW で（x64・x86。無ければ Docker を使います）:

```bash
scripts/build-win.sh
```

`WinUsb_QueryPipeEx` は Windows 8.1 以降にしか無いので、`GetProcAddress` で解決しています（Windows 7 でも読み込めます）。

`tests/test_core.cpp`（メッセージの組み立て・読み取り、ファームの分割、TS の区切り）は Linux でも動きます。

```bash
cmake -S . -B build-test && cmake --build build-test && ctest --test-dir build-test
```

## ライセンス

MIT（`LICENSE`）。`include/IBonDriver*.h` は BonDriver の公開インターフェースです。  
Siano の手順と値は Linux の `drivers/media/common/siano`・`drivers/media/usb/siano`（GPL-2.0）を読んで調べたもので、コードは書き下ろしです。  
メーカーのドライバー・ファームウェアは、このリポジトリに含みません。
