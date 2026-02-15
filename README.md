# RP2040 DCS FFB Probe (2-axis HID PID)

DCS World が Force Feedback (HID PID) コマンドを送ってくるかを最短で確認するための、**モータ制御なし**の受信モニタ用ファームです。RP2040 は Windows に **2軸(X/Y)のFFBジョイスティック**として認識され、受信したPIDレポートをUARTへ出力します。

## Build

前提: `pico-sdk` と ARMツールチェーン(`arm-none-eabi-gcc`) が使えること。

```bash
cmake -S . -B build -G Ninja \
  -DPICO_SDK_PATH=/home/nero/workspace/pico-sdk \
  -DPICOTOOL_FETCH_FROM_GIT_PATH=/home/nero/workspace/pico-tools
cmake --build build -j
```

生成物: `rp2040_dcs_ffb_probe.uf2`

## Flash

BOOTSELでマスストレージとして認識させ、UF2をコピー。

## UART log

- UART0 115200 8N1
- TX=GPIO0, RX=GPIO1 (Picoデフォルト)
- GNDも接続
- 起動後 `alive ...` が1秒ごとに出ます（UART配線/設定の確認用）
  - `ffb_out` が増えれば、ホストからFFB(Output)レポートが来ています
  - `get_pool` は `PID_POOL` を読まれた回数です（FFB機能チェックの初期動作で増えることがあります）
- 起動時に `usb_serial=0004` のように表示されます（Windowsの記述子キャッシュ回避のため値を更新することがあります）

## DCSでの確認

1. Windowsで `joy.cpl` を開き、デバイスがジョイスティックとして見えることを確認
2. DCS: `Options -> Misc. -> Force Feedback` を有効化
3. 任意の機体/ミッションを開始（機体によってFFB出力の有無があります）
4. UARTログに `Device Control` / `Create New Effect` / `Set Effect` / `Set Condition` 等が出れば通信できています

補足:
- DCS側でFFBが出ない場合でも、DirectInputのFFBテストツールで出力できるなら「HID PIDとしては成立」しています（DCS側の設定/機体依存の切り分けに有効）。
- 簡易なWindows用のDirectInputテストコードを `host_win/` に置いてあります（`host_win/README.md`）。
