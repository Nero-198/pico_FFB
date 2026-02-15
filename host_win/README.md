# Windows DirectInput FFB Test (切り分け用)

DCSがFFB(Output)レポートを送ってこない場合、まず **Windows/DirectInput がこのデバイスを「FFB対応」と認識しているか** を切り分けます。

このフォルダの `dinput_ffb_test.c` は、DirectInputでデバイスを探して **Constant Force / Spring / Damper** を数秒だけ発生させます。

- 既定ターゲット: `VID=0xCAFE, PID=0x4020`
- `--name` / `--index` / `--any` で別デバイス（例: vJoy）も検証できます
- `--effect spring|damper|constant|all` で効果を選べます（条件効果の更新は `--update-ms 50` など）

## 期待する挙動

このプログラム実行中に、Pico側UARTログに以下が出れば「Windows→デバイスへのFFB経路」は成立しています:

- `DeviceControl: ...`
- `CreateNewEffect: ...`
- `SetEffect: ...`
- `EffectOperation: ...`

加えて、コンソール側で以下になれば「DirectInputがFFBデバイスとして認識」できています:

- `caps.dwFlags ... (FORCEFEEDBACK=yes)`
- `effects_count` が 1 以上

補足（`0x80040154` の切り分け）:
- DirectInputの `0x80040154` は多くの場合 `DIERR_DEVICENOTREG`（= `REGDB_E_CLASSNOTREG` と同値）で、「デバイスのFFB効果が**OEMForceFeedback レジストリ**として登録されておらず、DirectInputが効果一覧を作れない」時に出ます。
- `EnumEffects` が 0 個 / `GetEffectInfo(ConstantForce)` が `0x80040154` / `CreateEffect(ConstantForce)` が `0x80040154` の組み合わせは、このパターンを強く示唆します。
- まず以下のキーが存在するか確認し、無ければ追加してください（HKCU/HKLMどちらが参照されるかは環境差があります）:
  - `HKEY_CURRENT_USER\\System\\CurrentControlSet\\Control\\MediaProperties\\PrivateProperties\\Joystick\\OEM\\VID_CAFE&PID_4020\\OEMForceFeedback\\Effects\\{13541C20-8E33-11D0-9AD0-00A0C9A06E35}`
  - `HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Control\\MediaProperties\\PrivateProperties\\Joystick\\OEM\\VID_CAFE&PID_4020\\OEMForceFeedback\\Effects\\{13541C20-8E33-11D0-9AD0-00A0C9A06E35}`
- `HKCR\\CLSID\\{13541C20-...}` を探す手法は、DirectInputのエラー値とCOMの `REGDB_E_CLASSNOTREG` が衝突するためミスリードになりがちです（効果GUID自体はCOMクラスである必要はありません）。
- `CoCreateInstance(guidFFDriver)` は **デバイスに紐づくFFBドライバ(例: Microsoft USB PID Class Driver / pid.dll)** の生成確認として有効です。

## OEMForceFeedback レジストリ（暫定ワークアラウンド）

このリポジトリ同梱の `.reg` で、`VID_CAFE&PID_4020` のOEMForceFeedback(最低限 Constant Force + Spring + Damper)を追加できます:

- ユーザー単位（管理者権限なし）: `oem_ffb_VID_CAFE_PID_4020_HKCU.reg`
- システム全体（管理者権限が必要）: `oem_ffb_VID_CAFE_PID_4020_HKLM.reg`

適用コマンド（PowerShell）:

```powershell
# HKCU (管理者不要)
reg import .\oem_ffb_VID_CAFE_PID_4020_HKCU.reg

# HKLM (管理者PowerShellで実行)
reg import .\oem_ffb_VID_CAFE_PID_4020_HKLM.reg
```

削除コマンド:

```powershell
reg import .\oem_ffb_VID_CAFE_PID_4020_REMOVE_HKCU.reg
reg import .\oem_ffb_VID_CAFE_PID_4020_REMOVE_HKLM.reg
```

適用後は **USBを抜き差し** してから `dinput_ffb_test_x64.exe` を再実行してください。

元に戻す場合:

- `oem_ffb_VID_CAFE_PID_4020_REMOVE_HKCU.reg`
- `oem_ffb_VID_CAFE_PID_4020_REMOVE_HKLM.reg`

## 既知の注意

- Windows Terminal / VSCode 経由で起動すると `GetConsoleWindow()` が取れない場合があるため、プログラム側で隠しウィンドウを作って `SetCooperativeLevel` に渡すようにしています。
- `dinput_ffb_test_x64.exe`(64bit) と `dinput_ffb_test_x86.exe`(32bit) を同梱しています。片方だけ `0x80040154` になる場合は、Windows側のCOM登録/ランタイム差の可能性があります。
- `--list` で列挙された `idx` は、その実行時の列挙順です（USB抜き差し等で変わる可能性あり）。

## vJoy で DirectInput を切り分ける

1) まず列挙（vJoyの `idx` を探す）

```bat
dinput_ffb_test_x64_mingw.exe --list
```

2) vJoyを選択して Constant Force を試す（どちらか）

```bat
dinput_ffb_test_x64_mingw.exe --name vjoy
```

```bat
dinput_ffb_test_x64_mingw.exe --index <idx>
```

期待: `FORCEFEEDBACK=yes` / `effects_count>=1` / `CreateEffect(ConstantForce)` 成功。

## ビルド（Visual Studio Developer Command Prompt）

Windows SDK が入っている前提（通常 Visual Studio / Build Tools でOK）。

```bat
cl /nologo /W4 dinput_ffb_test.c /link user32.lib ole32.lib dinput8.lib dxguid.lib hid.lib
```

実行:

```bat
dinput_ffb_test.exe
```

## ビルド（MSYS2 MinGW-w64）

```bash
gcc -O2 -Wall dinput_ffb_test.c -lole32 -ldinput8 -ldxguid -luser32 -lhid -o dinput_ffb_test.exe
./dinput_ffb_test.exe
```
