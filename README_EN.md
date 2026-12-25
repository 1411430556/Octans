<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/octans-wordmark-dark@2x.png">
    <source media="(prefers-color-scheme: light)" srcset="assets/octans-wordmark-light@2x.png">
    <img alt="Octans" src="assets/octans-wordmark-dark@2x.png" width="360">
  </picture>
</p>

<h3 align="center">Real-time wireless peripheral battery in your Windows taskbar</h3>

<p align="center">
  Lightweight &amp; native · 2.4G &amp; Bluetooth mice, keyboards, headsets, controllers · typically <b>0% CPU</b> and <b>&lt; 5 MB RAM</b> at idle, no vendor bloat
</p>

<p align="center">
  <a href="README.md">简体中文</a>
  ·
  <b>English</b>
  ·
  <a href="https://github.com/s0ng1v/Octans/releases/download/v2.1.28/Octans-Setup-v2.1.28.exe"><b>Download (v2.1.28)</b></a>
  ·
  <a href="https://atomgit.com/gcw_dkdsv0bD/Octans/releases/download/v2.1.28/Octans-Setup-v2.1.28.exe">CN Mirror</a>
  ·
  <a href="#supported-brands--devices">Supported Devices</a>
</p>

<p align="center">
  <a href="https://github.com/s0ng1v/Octans/releases/download/v2.1.28/Octans-Setup-v2.1.28.exe"><img alt="Download v2.1.28" src="https://img.shields.io/badge/download-v2.1.28-E05D44"></a>
  <a href="https://github.com/s0ng1v/Octans/releases"><img alt="Total Downloads" src="https://img.shields.io/endpoint?url=https://raw.githubusercontent.com/s0ng1v/Octans/badges/downloads-en.json"></a>
  <a href="LICENSE"><img alt="License GPL-3.0" src="https://img.shields.io/badge/license-GPL--3.0-007EC6"></a>
  <img alt="Platform Windows 10/11" src="https://img.shields.io/badge/platform-Windows%2010%2F11-007EC6">
  <img alt="Idle CPU 0%" src="https://img.shields.io/badge/CPU-0%25-44CC11">
  <img alt="Idle RAM <5MB" src="https://img.shields.io/badge/Idle_RAM-%3C5MB-6366F1">
</p>

<p align="center">
  <a href="https://trendshift.io/repositories/391363?utm_source=trendshift-badge&amp;utm_medium=badge&amp;utm_campaign=badge-trendshift-391363" target="_blank" rel="noopener noreferrer"><img src="https://trendshift.io/api/badge/trendshift/repositories/391363/daily?language=C" alt="s0ng1v%2FOctans | Trendshift" width="250" height="55"/></a>
  <a href="https://trendshift.io/repositories/391363?utm_source=trendshift-badge&amp;utm_medium=badge&amp;utm_campaign=badge-trendshift-391363" target="_blank" rel="noopener noreferrer"><img src="https://trendshift.io/api/badge/trendshift/repositories/391363/weekly?language=C" alt="s0ng1v%2FOctans | Trendshift" width="250" height="55"/></a>
</p>

<p align="center">
  <img alt="Octans Real-time Wireless Peripheral Battery Overview" src="assets/screenshots/octans-banner-en.png" width="100%">
</p>

<p align="center">
  <img alt="Octans / Nebula / Pulsar Three Tray Icon Styles Comparison" src="assets/screenshots/octans-styles-en.png" width="100%">
</p>

---

## Highlights

- **Automatic device recognition**. After a successful battery reading, Octans remembers compatible detection methods locally. On subsequent launches and after updates, it tries these methods first and shows live readings while continuing to discover new devices. If you change receivers or a query fails, Octans tries other compatible methods automatically.
- **At-a-Glance Taskbar Battery**: Click any device card in the panel to pin it directly to the Windows system tray or render live battery capsules directly on the taskbar (with multi-monitor selection and a standalone taskbar-only mode).
- **Ultra-Low Resource Footprint**: Typically uses **0% CPU** and **< 5 MB RAM** at idle. Memory use can rise briefly when icons change or the panel opens. Octans loads no 3D graphics drivers or browser runtimes. Panel buffers are released automatically when hidden, with zero telemetry (automatic checks run at 24-hour intervals by default on new installations. Upgrades preserve your preference).
- **Plug-and-Play**: Supports **122 mainstream brands** of 2.4G wireless mice, keyboards, headsets, and gamepads, automatically tracking USB 2.4G receiver hot-plug events and Windows sleep/wake cycles with no vendor driver software required.

---

## Download & Install

Download the installer **`Octans-Setup-v2.1.28.exe`** and double-click to install (supports silent startup at login and standard Windows uninstallation):

| Channel | Description | Link |
|---|---|---|
| **GitHub Releases (Recommended)** | Official global releases & version archive | [Download Octans-Setup-v2.1.28.exe](https://github.com/s0ng1v/Octans/releases/download/v2.1.28/Octans-Setup-v2.1.28.exe) · [Releases Page](https://github.com/s0ng1v/Octans/releases/latest) |
| **CN Mirror (AtomGit)** | High-speed direct download in Mainland China without login | [Download Octans-Setup-v2.1.28.exe](https://atomgit.com/gcw_dkdsv0bD/Octans/releases/download/v2.1.28/Octans-Setup-v2.1.28.exe) · [All Releases](https://atomgit.com/gcw_dkdsv0bD/Octans/releases) |

> After upgrading, you may need to pin some ATK mice to the taskbar or tray again and reapply their custom names.

Installer **2.63 MiB** (2,754,378 bytes) · App **1,000 KiB** · CLI **383 KiB**.

> **Tips**:
> 1. If Windows hides the newly installed tray icon inside the `^` overflow menu, drag it out to the taskbar once to keep it permanently visible.
> 2. Right-click a device card, tray icon, or taskbar indicator to rename the device or change its theme, icon, style, and size. Open **Device settings** for low-battery alerts, polling interval (15 seconds by default), and display location. On supported devices, **After detection** offers **Auto (default)**, **Passive only**, or **Active only**. Initial detection stays automatic. Active only uses known queries and sends no probes to passive-only devices.
> 3. Open **… → Global settings** in the top right of the panel to manage startup, update checks, and language. Selecting a global theme or polling interval applies just that setting to all devices. When you check for updates or click Update in **About Octans**, Octans checks AtomGit and GitHub for the newest verifiable stable release. It verifies the SHA-256 checksum before installation and checks the installed app version before relaunching.
> 4. Place the taskbar indicator at either edge or on either side of the app icons. Customize its position, background opacity, corner radius, and battery digits. With the percentage visible, drag **Icon gap** in global or device settings for a live preview. The range is −6 to 12 (default 2). Negative values center the icon and text together on horizontal taskbars. Vertical taskbars treat negative values as zero. Nebula icons can match the theme or stay white. Enable **Hide sleeping devices** in global settings to hide taskbar indicators until the devices wake up. The tray panel still lists sleeping devices. This option is off by default.
> 5. In **Global settings → AI device setup**, enter each device’s brand, model and connection. Follow the guided diagnostics for each device. Review the raw reports, then choose **Copy prompt** to copy the complete reports for your coding agent.
> 6. In **Settings → Support ticket**, device requests and bug reports use the same read-only diagnostics. Suggestions need no report. Nothing is uploaded automatically. Paste the report or attach the full .txt file on GitHub and review it before submitting.
> 7. For standalone diagnostics, open **Global settings → Device diagnostics** above the ticket entry. You can also open **Octans 设备诊断 (Diagnostics)** from the Start menu or double-click `Octans-Diagnostics.cmd` in the installation folder. Select the device type and connection to start recording. Unplug and reconnect the receiver or cable for that device, or reconnect it over Bluetooth. If you cannot reconnect or the wizard does not advance, choose **Skip to full scan**. Check the report for information about other peripherals before sharing it. Confirm each step after switching power or connecting the cable. Skip steps that do not apply. For stale readings, keep Octans running and leave the last step open until the battery changes.

---

## Supported Brands & Devices

Supports wireless mice, keyboards, headsets, and gamepads from **122 brands** (plus 5 ODM platforms + standard HID / Bluetooth / Apple BLE / XInput fallbacks) out of the box (some models have not been hardware-tested yet and may not be detected — feel free to open an Issue):

| Brand | Supported Devices & Popular Models |
|---|---|
| **Logitech / Astro** | G PRO / GPW series, PRO X3 SUPERSTRIKE (first pairing slot only on the new C54F interface), G502 / G903 / G304, MX series mice, M720 Triathlon Bluetooth mouse; G915 / MX Keys keyboards; G435 (`0ADF` receiver) / G533 / G535 / G733 / G935 / PRO X / PRO X 2 LIGHTSPEED (0AF7 rev0100 only), **Astro A50 Gen 3/4/5/X & A20** wireless headsets |
| **Apple / Beats** | **AirPods 4 (hardware-verified)**, AirPods 1/2/3/Pro/Pro 2/Max & Beats wireless audio devices (left / right / charging case split battery levels) |
| **Razer** | DeathAdder V3/V4 Pro, Viper V2/V3/V4 Pro, Basilisk wireless mice; BlackWidow / DeathStalker wireless keyboards; BlackShark V2 Pro / V2 HyperSpeed / V3, Barracuda (including the `1532:053C` and the Barracuda X `1532:0552` receiver), and Kraken Kitty V3 Pro headsets |
| **Corsair / SteelSeries / HyperX / ROCCAT / AKG / Alienware** | Corsair Dark Core Pro SE / M75 mice, **K65 PLUS keyboard**, **Void v2 / Void Elite / Virtuoso SE·XT·Max / HS80 Max·RGB headsets**; SteelSeries Aerox / Rival 3 mice, **Apex Pro TKL / Mini Wireless keyboards**, Arctis 1 / 7 / 7+ / 9 / Pro / Nova 3·5·7·Pro·Elite / **GameBuds & GameBuds X**; HyperX Cloud II (HP & **Kingston**) / III / Alpha / Flight & **Pulsefire Haste** mice; **ROCCAT Syn Max Air**; **AKG N9 Hybrid**; **Alienware AW920H / Pro Keyboard** |
| **ASUS ROG & TUF / Lenovo / MSI / Cooler Master** | ASUS ROG **Harpe Ace Mini / OMNI Receiver** / Keris / Gladius mice, Strix Scope RX TKL / Scope II 96 / Azoth / Claymore II / Falchion keyboards, **ROG Cetra Open Wireless / ROG Delta II / ROG Strix Go 2.4 / ROG Pelta (2.4G) / TUF H3 Wireless headsets**; Lenovo **Legion M600 / M600s / M600s Qi**, **Legion M6X series (M6X S / SE / L)** and **M6X Pro / Pro 8K (2.4G)** & VoIP headsets; **MSI VERSA 300 Elite / VERSA PRO / Clutch GM31 · GM41**; **Cooler Master MM712 / MM731** |
| **Sony / Jabra / Poly / Turtle Beach / Skullcandy / JBL / iKF / EPOS / MOONDROP / FIFINE / Misiom** | Sony **INZONE Buds / INZONE H9 (1st generation) / INZONE H9 II·H5·H6 Air** / PULSE 3D; **Jabra Link 380 / 390**; **Poly BT600**; **Turtle Beach Stealth Pro II / 600 PC Gen 3 / 700 Gen 3 / Atlas Air**; **Skullcandy PLYR / 720**; JBL **Quantum 810 / 910**; **iKF (V11 Pro / V11 Pro 2.0 / King G / A30 etc.)**; EPOS H3PRO; **MOONDROP GM01 Pro**; FIFINE HT6; **Misiom (Aries Pro / Aries Ultra / Alpha Pro / Scorpio)**; Audeze Maxwell |
| **Cherry / Colorful / FL-ESPORTS / DURGOD / GANSS / LANGTU / XINMENG / KZZI / JamesDonkey / WEIKAV / 1STPLAYER / IQUNIX / Keychron / Lofree / NuPhy / Red Square / 8BitDo** | **CHERRY MX 8.3 TKL / MX 3.0S Wireless**, **MW5500**, and **XTRFY Wireless Mouse**; **Colorful Qingyu 98 Pro**; **FL-ESPORTS FL980 V2 Pro / FL980 V2 / FL980 V3 / CMK75 / CMK98 / FL750**; DURGOD wireless keyboards; **GANSS XS75T / XS98T (2.4G) / GS3075T / GS3104T PRO / GS3108T PRO (older 2.4G revision)**; **LANGTU T87 / T87 Ultra / T88 / LT95 (V2) / LT75 (Pro) / F88 / L99**; **XINMENG M87 Pro V2 (2.4G)**; **KZZI (K98 Pro / K75 V2 / I75 / Z75 / Z98)**; **JamesDonkey**; **WEIKAV NUT75**; **1STPLAYER NEO108 V2**; IQUNIX keyboards & mice; **Keychron M3 (1K/4K/8K) series mice** & wireless keyboards, Lofree Flow Lite84 / Hyzen, **NuPhy WH80**, **Red Square Alumix TKL**, **8BitDo Retro 87 / Ultimate 2**, and generic VIA/QMK battery keyboards |
| **Dareu** | A3 wireless headset (2.4 GHz, awaiting hardware verification) |
| **Rapoo** | **aesco A83 Air**, **MT760 NL NearLink / MT760 / Mini / MT560 / MT550 / MT750 / VT7ULTRA NL**, **VT9 Air / VT9 Pro (1K & 4K V2M) / VT1 Pro / VT3 Pro Gen-1 series** (2.4G/wired) & **VT0 / VT0 MAX / VT0 Air MAX / VT3 V2 / VT3 MAX / VT3 MAX V2 / VT3S MAX (V2) / VT4 V2 / VT7 (Pro / MAX / Air MAX) V2 / VT9 MAX V2 / VT9 Pro V2 / VT9S Air MAX V2 Gen-2** wireless mice, V700DIY keyboards |
| **EDIFIER / HECATE** | HECATE G5 MAX / V2 / Dock / G4 MAX / G3 MAX / G3 / G2 MAX / G2 MAX Standard / V5 MAX / V3 MAX / AIR3 wireless headsets, GX03 ULTRA / GX05 Master / GX07 ULTRA TWS earbuds, G5M / G3M / G3M ULTRA / G2M mice; EDIFIER Halo Space / Evo Space headphones & TempoHub peripherals (plus direct Bluetooth headphone battery readout) |
| **ATK / VXE / VGN / Scyrox / LAMZU / Ninjutso / Pulsar / WLmouse / Waizowl / Arbiter / Sprime / Kysona / Metapanda / Press Play** | ATK ZERO (2.4 GHz / wired), ATK PHANTOM / **ATK 8K L0 / 8K M1** (8K receiver), ATK / VXE Dragonfly R1, F1, A9, X1, U2 Pro, V3 Nearlink mice, **VGN Dragonfly F1 V2 SE / F1 V5 Turbo+ / 3 MINI Turbo+**, and **VGN Dragonfly King / Falcon 3 Extreme / Siren V2 wireless headset**, **VGN N75 Pro / N75 V2 / V108 / V98 Pro V4 (1K / 8K / TIMI) / VXE75 V2** / **ATK A87 Ultra / A98 Ultra / V75X Ultra** keyboards; **Scyrox** (2.4G/wired); LAMZU Maya X / Inca / Atlantis; Ninjutso **Sora V3** / Sora V2; Pulsar X2 / Xlite; WLmouse Beast X; **Waizowl OGM 8K**; **Arbiter Studio Akitsu series**; **Sprime PM1**; **Kysona Chimera V2**; **Metapanda M6 8K**; **Press Play ICARUS V2**; G-Wolves / VAXEE / NZXT / Hitscan / Glorious / Endgame Gear / Zaopin Z1 Pro·Z2 |
| **MCHOSE** | A7 (including A7 V3 Ultra+) / M7 / L7 / G3 / G7 / G7 MAX / A5 / K5 / R7 mice; G87 V3 / K87 V3 / G98 V3 / K99 V3 / G87 V2 / G75 V2 / K87S / X75 / Z75 & magnetic/mechanical keyboards; **G9 Pro / R9 / X9** / V9 / V9 Pro / V9 Turbo / V9 Pro 2 / S9 headsets |
| **LEOBOG / AULA / WOB / PMO / Akko / MonsGeek** | LEOBOG Hi75C Pro / Hi98 Pro / Hi87 Pro / Hi8 / AMG65 keyboards and M9 / M9 Pro / GM2 / LB-M1Pro mice; AULA **G9 wireless headset**, **HERO 68 XS magnetic keyboard**, **SC580 / SC900 Pro / Kunlun X5 Ultra / Kunlun L5 Ultra / A7Pro wireless mice**, **X9 Ultra**, **F98Pro V3 / F87 Pro V2** (manual battery refresh for the F87ProV2D 2.4 GHz receiver) / F75 / F87 / F99; WOB Rainy75 / Rainy75 V2 / Zen65 / Rainy S1; **PMO Aurora80 / WAVE 75 / PMO 80 / P75**; Akko / MonsGeek tri-mode keyboards (including FUN60 Pro / **Air 01**) and Akko **V9 Ultra / V9 Dash Pro** mice |
| **JD Jingzao** | JZ M5 (2.4 GHz) |
| **Xiaomi / VALKYRIE / RAWM / CHAOS / EWEADN / Darmoshark / Delux / Inphic / AJAZZ / Dareu / Redragon / ELECOM / Niceboy / Fantech** | **Xiaomi Wireless Mouse 4 Pro / Xiaomi Mouse X1**; **VALKYRIE VK75 / VK99 / VK99 Pro keyboards & VK M3 Pro / M3 Lite / M3 / M1 / M2 / M5 / M7 Pro mice**; **RAWM SA-MH01 / MH01 Pro / SH01 / ES21**; **CHAOS M1 / M1 PRO / M2 PRO / M3 PRO**; **EWEADN A5 / A5 Pro / A5 Ultra / Smart875 / X23 Pro / X23 SE / S9 series (2.4G & wired, including the `103D` receiver) / H2**; Darmoshark M3 V2 (8K receiver) / M3 / M3S / M2 / M5 / N3 / N5; **Delux M618XSD / M800 Pro / M900 Pro+**; **Inphic IN10 / In9 Pro / IN7 Pro / KP 8K / M9 (2.4G)**; AJAZZ **AJ199 / AJ159NL P NearLink** / AJ179 / AK820 / **AK992**; **Dareu A98 / A955 / A950** / A900; Redragon **M690 PRO / K1NG M999** / M991 / M918; **ELECOM BlueLED**; **XIBERIA K03S (2.4G / Esports Edition / Wireless 7.1) / CROCIRIS X7 / X7 Pro Max / Ultra Max / DARKRIM SHADOW / Zebronics**; **Niceboy MW400 / Fantech Raigor III** |
| **GM3323D / GM3324D Pro (戴记严选)** | 2.4 GHz receiver, battery shown in 10% steps |
| **Machenike / ThundeRobot / INCOTT / Attack Shark / Bloody / Royal Kludge & Bytech 916** | Machenike L8 MAX / **L7 Arctic · L7 Mix**, ThundeRobot **ML903 NearLink** / ML7 (2.4G) / ML9 mini / X7s Pro·Max·Ultra; INCOTT **G23 Pro** / G23 / G24 / Ghero / Zero; Attack Shark G3 Pro / X11 / X3 / **X3 Max** / X6 / R1; A4Tech Bloody SG5 Pro 8K; **Royal Kludge (RK R65 / RK987 / R87 Pro V2 (2.4G) / R98Pro V2 / M87)** & Bytech 916 tri-mode keyboards (VGN V98Pro V3 / V87 V2 / V108, GravaStar) |
| **LunaFury** | LUNA33 EVO (2.4 GHz, community tested) |
| **Oyrein / Scyrox / Rapoo / ATK / VGN** | PONG ZERO, V12L / V12M / V12L Ultra / V12M Ultra / V6S / V8s / V10 / LX08, VT3S V2 / VT7S V2 / VT6 MAX and several Air MAX V2 models, ATK 8K M, F1 V3 PIKACHU Edition (2.4 GHz / wired), Falcon 3 Extreme+. Some new connection modes await hardware verification. |
| **ZhuAudio** | ZG4 wireless headset (2.4 GHz) |
| **iLovbee / ROSESELSA / Beitong** | B75pro and iLovbee B98 (2.4 GHz) keyboards, FIRST ANGEL earbuds with separate left, right and case readings, and KP40A controller |
| **TOGAR / HP** | **TOGAR T9 / T9 2.0 / T9-TFT / T9 RGB** keyboards (wired) and the **HP Engineer 1** mouse (2.4G) |
| **Flydigi Direwolf 3** | 2.4 GHz and wired USB in DInput mode, pending hardware verification |
| **Controllers & Bluetooth Peripherals** | **Leadjoy Xeno Pro (TianJian Pro) / Guangjian Plus (2.4 GHz)**, **Flydigi** Vader 2/3/4/5 Pro · Apex 3/4/5/6 · Direwolf 2/4, **GameSir Super Nova (T4 Nova Pro) / Tarantula Pro (T3 Pro) / Cyclone 2 / Nova 2 Lite / G7 Pro / G7 Pro 8K PC (Nioh 3 Edition)**, **Beitong KP40D / KunPeng**, **Sony PlayStation DualSense / Edge (PS5 USB+BT) & DualShock 4 (PS4 USB+BT+Official Wireless Adapter)**, **NVIDIA SHIELD**, **Amazon Luna**, **SInput (ProGCC etc.)**, Xbox / XInput ecosystem, 8BitDo, Nintendo Switch Pro / Joy-Con, Steam Controller; plus most standard Bluetooth mice, keyboards, and headsets |

See [docs/当前已支持外设清单.md](docs/当前已支持外设清单.md) for the detailed device list and hardware verification notes (in Chinese).

---

## Developer Guide & Build from Source

> The section below is intended for developers or users building from source.

### Architecture & Lightweight Design

- **Pure Native Zero-Dependency Stack**: C11 backend protocol engine with Win32 + Direct2D / DirectWrite lightweight software rendering (avoiding persistent D3D11/GPU module loading and unbinding IME from non-input windows); zero Electron / Chromium / WebView2 / .NET / `libstdc++` runtime dependencies.
- **Tiny Footprint**: `Octans.exe` is only ~**1,000 KiB**, and the standalone CLI `octans-cli.exe` is ~**383 KiB**.
- **On-Demand Cleanup & Zero Static Network Imports**: Releases off-screen panel surfaces and trims working set when collapsed; zero static network DLL imports in PE tables (`winhttp.dll` and `bcrypt.dll` are dynamically loaded only during update checks/downloads and immediately unloaded afterward).

### Repository Layout

```text
core/       Low-level HID, SetupDi Bluetooth, XInput & cfgmgr32 hot-plug (C11)
engine/     Multi-vendor wireless protocol engine, compile-time obfuscated tables, external rules & config (C11)
ui/         Native Win32 / Direct2D / DirectWrite UI, liquid wave renderer & tray integration
app/        Desktop application entrypoint (single-instance mutex, hot-plug/power events, worker loop)
cli/        Standalone headless CLI tool (list --json, test-rule, probe --dump)
include/    Stable C ABI headers and version definitions
assets/     Octans brand visual assets and multi-DPI icons
installer/  Inno Setup script and one-click packaging script
tests/      Unit tests covering protocol parsing, scan replay, table lookup, deduplication, ABI, settings layout, low battery alerts and updater behavior (11641 assertions)
```

### Build from Source

Requires Windows 10/11 and the LLVM-MinGW (UCRT) toolchain (plus Inno Setup 6 for packaging):

```powershell
# Build CLI, run all 11641 unit test assertions, and build build\Octans.exe
powershell -ExecutionPolicy Bypass -File .\build.ps1

# Build and package the Windows installer (outputs dist\Octans-Setup-v2.1.28.exe)
powershell -ExecutionPolicy Bypass -File .\installer\package.ps1

# Build and launch the hardware-free UI preview demo
powershell -ExecutionPolicy Bypass -File .\ui\build_ui.ps1
.\build\octans_ui_demo.exe
```

---

## License & Trademark

- **Source Code License**: Source code is licensed under [GNU General Public License v3.0 (GPL-3.0-only)](LICENSE). Any modified or redistributed versions must disclose full source code under the same GPL-3.0 terms.
- **Brand & Visual Assets Reserved**: The `Octans` name, logo, wordmark, app icons, and screenshot assets (all brand visual files under `assets/`) are **excluded from GPL-3.0 with all rights reserved** — see [TRADEMARK.md](TRADEMARK.md). Derivatives must remove and replace them with independent branding.
- **Copyright & Commercial Licensing**: Copyright `s0ng1v`. Contact the author for non-GPL commercial licensing.

---

## Community

First launched and recommended on the **[LINUX DO](https://linux.do)** community — grateful for its sincere, friendly, and professional open-source atmosphere. Feel free to join the discussion there or open a GitHub Issue to request support for new peripherals.
