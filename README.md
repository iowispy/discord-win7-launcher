<p align="center">
  <img src="assets/icon.png" alt="Discord Win7 Launcher Icon" width="128" height="128" />
</p>

<h1 align="center">Discord Win7 Launcher &amp; Patcher</h1>

<p align="center">
  Run the official desktop <strong>Discord</strong> (Electron 44 / Chromium 152, x64) with working <strong>voice chat (E2EE/DAVE)</strong> and <strong>screen share</strong> on <strong>Windows 7 SP1 x64</strong> via <strong>VxKex-NEXT</strong>.
</p>

---

## Disclaimer &amp; Risks

> [!WARNING]
> **Read before using:**
> - **Unofficial community tool.** This project is not affiliated with, endorsed by, or supported by Discord Inc. or Microsoft.
> - **Discord Terms of Service.** Modifying client binaries (`Discord.exe`, `discord_voice.node`, `build_info.json`) technically violates Discord's Terms of Service. While compatibility patches are not known to trigger account bans in practice, **you use this software entirely at your own risk**.
> - **System modifications.** The patcher requires Administrator privileges once to update `KxBase.dll` and `KxDx.dll` in `C:\Program Files\VxKex\Kex64` and configure VxKex-NEXT registry entries (`Image File Execution Options`).
> - **Antivirus / SmartScreen false positives.** `DiscordWin7.exe` is an unsigned native executable that embeds 3 DLLs, modifies registry keys, and binary-patches `.exe`/`.node` files. Security software may flag it as suspicious. All source code and patches are open in this repository so you can audit and compile everything yourself.
> - **No Discord files included.** This repository does **not** host or distribute any proprietary Discord binaries or modules.
> - **Future Discord updates.** Voice patches use byte-pattern scanning rather than hardcoded offsets, so minor Discord updates should keep working. However, major changes to Discord's Rust audio engine (`win_audio_device`) or Electron runtime may break compatibility until the patcher is updated.

---

## What Works

Tested on **Windows 7 Ultimate SP1 x64 (`6.1.7601`)** with **Discord `1.0.9275`** (Electron 44.13.2 / Chromium 152 / Node 24.24):

- Official Discord desktop UI &amp; login
- Text channels, DMs, attachments, servers
- Bidirectional **Voice Chat** (microphone + speakers + E2EE / DAVE)
- **Full-screen Screen Share** (VP8)
- **Smart single-file launcher (`DiscordWin7.exe`)**:
  - Launches Discord silently with the required Chromium flags when all patches are already applied
  - Opens the GUI patcher/status menu automatically if any patch is missing, or manually if you hold **`Shift`** while opening (or run `DiscordWin7.exe --menu`)

---

## Requirements

1. **Windows 7 SP1 x64** (`6.1.7601`)
2. **[VxKex-NEXT](https://github.com/YuZhouRen86/VxKex-NEXT) `1.2.4.x`** (tested with `1.2.4.2487`) already installed in `C:\Program Files\VxKex`
3. **Installed Discord x64 (`%LOCALAPPDATA%\Discord\app-*`) + the `modules` folder**

> [!IMPORTANT]
> **About the `modules` folder (Important!):**
> On Windows 7, Discord's built-in updater frequently fails to download modules due to legacy Schannel / TLS 1.2 limitations. Because this project cannot legally redistribute Discord's proprietary files, **you must provide the `modules` folder yourself** — ask a friend on Windows 10/11 to send you their `%LOCALAPPDATA%\Discord\app-<version>\modules` folder, or obtain it by any other means, and place it inside your `%LOCALAPPDATA%\Discord\app-<version>\` directory before running the patcher.

---

## Quick Start

1. Download **`DiscordWin7.exe`** from the [Releases](../../releases) page.
2. Make sure **VxKex-NEXT `1.2.4.x`** is installed and your Discord folder (`%LOCALAPPDATA%\Discord\app-*`) has its **`modules`** folder in place.
3. Run **`DiscordWin7.exe`**.
   - On first run (when patches are missing), the GUI menu opens automatically.
4. Click **`Install / Repair Patches`** (accept the UAC prompt so it can update `KxBase.dll` / `KxDx.dll` and register `Discord.exe` in VxKex-NEXT).
5. Wait until all 8 status items show **`[OK]`**, then click **`Launch Discord`** (or **`Create Desktop Shortcut`**).
6. Next time, double-clicking `DiscordWin7.exe` (or the Desktop shortcut) launches Discord directly without showing the menu. Hold **`Shift`** while launching to reopen the menu.

---

## Known Limitations &amp; Screen Share Tips

- **Single-window / application screen share crashes the target app:**
  Discord's `DiscordHook` injection can crash target applications on Windows 7 / older GPU drivers. To avoid crashes, open Discord **User Settings → Voice &amp; Video → Screen Share** and **disable**:
  - `Use our latest technology to capture your screen`
  - `Use an experimental method to capture audio from applications`
  And under **Game Overlay**, disable **`Enable in-game overlay`**.
  Full-screen capture works reliably via VP8 software fallback.
- **Per-application audio capture (Soundshare):** Not supported on Windows 7 (requires Windows 10 2004+ WASAPI Process Loopback).
- **Krisp noise suppression:** Disabled on Windows 7 (`KRISP_INIT_ERROR_UNSIGNED`); use **Standard** noise suppression in Voice &amp; Video settings instead.
- **Auto-updates:** Disabled (`"disableUpdater": true` in `build_info.json`) so Discord doesn't loop on failed Schannel update checks or overwrite patched files.

---

## How It Works (Technical Breakdown)

`DiscordWin7.exe` applies and verifies 4 targeted compatibility fixes:

1. **`KxBase.dll` (VxKex-NEXT patch — `patches/vxkex-next/vxkex-next-discord-win7.patch`)**
   Fixes `Ext_UpdateProcThreadAttribute` in `01-Extended DLLs/KxBase/process.c` to also strip `PROC_THREAD_ATTRIBUTE_MITIGATION_POLICY` when Windows 7 returns `ERROR_BAD_LENGTH (24)` (not just `ERROR_NOT_SUPPORTED (50)`). Eliminates Chromium 152 GPU &amp; Network Service `exitCode=63 / systemErrorCode=24` crashes.
2. **`KxDx.dll` (VxKex-NEXT patch — `patches/vxkex-next/vxkex-next-discord-win7.patch`)**
   Adds `CreateDirect3D11DeviceFromDXGIDevice` returning `E_NOINTERFACE` so `discord_voice.node` loads cleanly on Windows 7.
3. **`kxgdi.dll` (`src/kxgdi/kxgdi.c`)**
   Minimal 2.5 KB forwarder DLL exporting 15 `GDI32.*` functions plus a stub `D3DKMTOpenAdapterFromLuid` returning `STATUS_NOT_SUPPORTED (0xC00000BB)`. `discord_voice.node` is patched to import `kxgdi.dll` instead of `GDI32.dll`.
4. **`discord_voice.node` WASAPI 1.0 binary patches (in `src/launcher/main.c`)**
   Modern Discord builds removed the legacy C++ WebRTC ADM and unconditionally use Rust `win_audio_device`, which relies on Windows 8/10 WASAPI APIs. The patcher applies 3 pattern-based fixes:
   - Replaces `IID_IAudioClient2` (`726778CD-F60A-4EDA-82DE-E47610CD78AA`) with Windows 7 `IID_IAudioClient` (`1CB9AD4C-DBFA-4c32-B178-C2F568A703B2`)
   - Patches `IAudioClient2::SetClientProperties` wrapper to return `Ok(())` (`xor eax, eax; xor edx, edx; ret`)
   - Strips `AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY` (`0x88000000`) from stream initialization flags (`0x88040000` → `0x00040000`), leaving `AUDCLNT_STREAMFLAGS_EVENTCALLBACK` intact

It also patches `Discord.exe`'s PE subsystem header to `6.1` (Windows 7), copies real module folders into `local_modules`, sets `localModulesRoot` + `disableUpdater` in `resources\build_info.json`, and launches Discord with:
```text
--no-sandbox --in-process-gpu --disable-gpu-compositing --disable-features=SkiaGraphite
```

---

## Building from Source

### Prerequisites
- Windows 7 SDK / Visual C++ x64 toolchain (`cl.exe`, `link.exe`, `rc.exe`)
- [VxKex-NEXT](https://github.com/YuZhouRen86/VxKex-NEXT) source tree (`1.2.4.2487` or compatible)

### Steps
1. Apply the VxKex-NEXT patch to your `VxKex-NEXT` clone and build `KxBase.dll` and `KxDx.dll` (Release x64):
   ```bash
   git apply path/to/patches/vxkex-next/vxkex-next-discord-win7.patch
   ```
2. Copy the compiled `KxBase.dll` and `KxDx.dll` into `build\`.
3. From a Visual C++ x64 developer prompt (or with Win7 SDK in `PATH`), run:
   ```powershell
   .\scripts\build.ps1
   ```
4. Output binary: `build\DiscordWin7.exe` (native x64 PE, subsystem `6.01`, zero external runtime dependencies).

---

## Credits &amp; Acknowledgments

- **[VxKex](https://github.com/i486/VxKex)** by **vxiiduu** — the original Windows 7 API extension layer.
- **[VxKex-NEXT](https://github.com/YuZhouRen86/VxKex-NEXT)** by **YuZhouRen86** — the actively maintained fork that makes modern Chromium/Electron possible on Windows 7 (currently paused until August 2027).
- **License:** Launcher and `kxgdi.dll` source code are released under the [MIT License](LICENSE). Patches to `VxKex-NEXT` remain subject to upstream project terms and attribution.
