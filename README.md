<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/octans-wordmark-dark@2x.png">
    <source media="(prefers-color-scheme: light)" srcset="assets/octans-wordmark-light@2x.png">
    <img alt="Octans" src="assets/octans-wordmark-dark@2x.png" width="360">
  </picture>
</p>

<h3 align="center">在任务栏实时显示你的无线外设电量</h3>

<p align="center">
  轻量原生 · 支持 2.4G 与蓝牙鼠键、耳机和手柄 · 空闲时通常为 <b>0% CPU</b>、<b>&lt; 5 MB 内存</b>，告别臃肿驱动
</p>

<p align="center">
  <b>简体中文</b>
  ·
  <a href="README_EN.md">English</a>
  ·
  <a href="https://atomgit.com/gcw_dkdsv0bD/Octans/releases/download/v2.1.28/Octans-Setup-v2.1.28.exe"><b>国内高速下载</b></a>
  ·
  <a href="https://github.com/s0ng1v/Octans/releases/latest"><b>GitHub Releases</b></a>
  ·
  <a href="#支持的品牌与外设">支持外设</a>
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
  <img alt="Octans 在任务栏实时显示你的无线外设电量" src="assets/screenshots/octans-banner.png" width="100%">
</p>

<p align="center">
  <img alt="Octans / Nebula / Pulsar 三套样式预览对比" src="assets/screenshots/octans-styles.png" width="100%">
</p>



## 功能亮点

- **自动记住设备的读取方式**。成功读取电量后，Octans 会在本机记住适用的识别方式。下次启动或更新后优先尝试，先显示已读到的实时电量，同时继续发现新设备。更换接收器或读取失败时会自动尝试其他适用方式，无需设置。
- **任务栏右下角一眼看电量**：点击面板中任意设备卡片，即可将其直接固定到 Windows 系统托盘或直接在任务栏渲染电量胶囊（支持多台外设同屏、多显示器选择与纯任务栏独立模式）。
- **常驻性能消耗极低**：空闲时通常为 0% CPU、< 5 MB 内存。图标变化或打开面板时，内存占用可能短暂上升。程序不加载任何显卡 3D 驱动或浏览器内核，闲置自动释放面板内存，全程零遥测（新安装默认开启自动检查更新，后台自动检查间隔为 24 小时，升级保留原有选择）。
- **即装即用**：支持 **122 家主流品牌**的 2.4G 无线鼠标、键盘、耳机与手柄，自动监听 USB 2.4G 接收器热插拔与电脑休眠唤醒，无需运行驱动程序。



## 下载与安装

推荐直接下载安装程序 **`Octans-Setup-v2.1.28.exe`**，双击一键完成安装（自动配置开机静默启动并支持 Windows 系统标准卸载）：

| 下载通道 | 说明 | 地址 |
|---|---|---|
| **国内高速下载（推荐）** | AtomGit 官方 CDN 免登录直下，国内网络流畅 | [直接下载 Octans-Setup-v2.1.28.exe](https://atomgit.com/gcw_dkdsv0bD/Octans/releases/download/v2.1.28/Octans-Setup-v2.1.28.exe) · [全部版本](https://atomgit.com/gcw_dkdsv0bD/Octans/releases) |
| **GitHub 官方发布** | 全球主发布页与完整版本归档 | [直接下载 Octans-Setup-v2.1.28.exe](https://github.com/s0ng1v/Octans/releases/download/v2.1.28/Octans-Setup-v2.1.28.exe) · [Releases 页面](https://github.com/s0ng1v/Octans/releases/latest) |

> 部分 ATK 鼠标升级后可能需要重新固定到任务栏或托盘，并重新设置备注名。

安装包 **2.63 MiB**（2,754,378 字节），主程序 **1,000 KiB**，CLI **383 KiB**。

> **使用提示**：
> 1. 首次安装运行后，若任务栏图标被系统折叠进右下角 `^` 箭头内，直接将其拖出到任务栏即可永久常驻显示。
> 2. 右键设备卡片、托盘图标或任务栏胶囊，可重命名或切换主题、图标、样式和大小。在「设备设置」中调整低电量警告、电量轮询间隔（默认 15 秒）和显示位置。部分设备还可以在「识别后电量读取」中选择「自动（推荐）」「仅被动监听」或「仅主动查询」。首次识别仍用自动模式。仅主动查询只使用已确认的读取方式，不会向纯被动设备发送探测指令。
> 3. 点击面板右上角「…」→「全局设置」管理自启、更新检查和界面语言。重新选择全局主题或轮询间隔时，所有设备仅同步这一项。在「关于 Octans」中手动检查或点击更新时，Octans 会向 AtomGit 和 GitHub 查询正式版，优先下载可核验的较新版本。安装前校验 SHA-256，重启前核对主程序版本。
> 4. 任务栏胶囊可放在两端或应用图标两侧，也可自定义位置、背景透明度、圆角和电量数字。开启电量数字后，在全局或设备设置中拖动「图文间距」即可实时预览，范围为 −6 至 12，默认 2。横向任务栏在负间距下将图标与文字一起居中，竖向任务栏按 0 处理负值。使用 Nebula 样式时，图标颜色可跟随主题或固定为白色。 在全局设置中开启「休眠时隐藏任务栏图标」后，设备唤醒时会自动恢复显示，休眠期间仍可从托盘查看。此项默认关闭。
> 5. 在**全局设置 → AI 适配助手**中填写厂商、型号和连接方式，多台设备会依次诊断。核对原始报文后，点击「复制提示词」交给编程助手。可滚动查看完整报告，复制时包含全部设备的记录。
> 6. 在**设置 → 工单**中可申请适配、反馈 Bug 或提出建议。设备和 Bug 工单使用同一套只读诊断，建议无需诊断。报告不会自动上传，请在 GitHub 粘贴报告或附上完整的 .txt 文件，检查后提交。
> 7. 单独诊断可从**全局设置 → 设备诊断**进入，入口在工单上方。也可在开始菜单打开「Octans 设备诊断 (Diagnostics)」，也可双击安装目录的 `Octans-Diagnostics.cmd`。选择设备类型和连接方式后，诊断会先记录当前状态。按提示重新插拔目标设备的接收器或连接线，蓝牙设备请断开后重连。若无法重连或未自动继续，点击「跳过并全面诊断」。随后按提示开关设备、插拔充电线，完成操作后点击确认。报告可能包含其他外设的信息，分享前请核对。不适用的步骤可跳过。要排查电量不更新，请保持 Octans 运行，在最后一步等待电量变化后再结束。



## 支持的品牌与外设

支持 **122 家具名品牌**（另含 5 大公模平台和蓝牙 / Apple BLE / XInput 通用协议）的 2.4G / 星闪无线外设、蓝牙设备与无线手柄，涵盖鼠标、键盘、耳机与手柄，即插即用（部分型号未经真机测试，可能会有检测不到的情况，欢迎提 Issues）：

| 品牌 | 支持设备与常见型号 |
|---|---|
| **罗技 Logitech / Astro** | G PRO / GPW 系列、PRO X3 SUPERSTRIKE（C54F 新接口仅第一个配对设备）、G502 / G903 / G304、MX 办公鼠键、M720 Triathlon 蓝牙鼠标；G915 / MX Keys 等键盘；G435（2.4G 接收器 `0ADF`） / G533 / G535 / G733 / G935 / PRO X / PRO X 2 LIGHTSPEED（0AF7 仅 rev0100）、**Astro A50 Gen 3/4/5/X & A20** 等无线耳机 |
| **Apple / Beats** | **AirPods 4（已实机测通）**、AirPods 1/2/3/Pro/Pro 2/Max 与 Beats 全系无线耳机（支持左耳 / 右耳 / 充电盒独立分部件电量） |
| **雷蛇 Razer** | 炼狱蝰蛇 V3/V4 Pro、毒蝰 V2/V3/V4 Pro、巴塞利斯蛇等鼠标；黑寡妇 / 噬魂金蝎无线键盘；旋风黑鲨 V2 Pro / V2 HyperSpeed / V3、梭鱼系列（含梭鱼 `1532:053C`、梭鱼 X `1532:0552` 接收器）与北海巨妖萌猫专业版 V3 无线耳机 |
| **海盗船 Corsair / 赛睿 SteelSeries / HyperX / ROCCAT / AKG / 外星人** | 海盗船 Dark Core Pro SE / M75 鼠标、**K65 PLUS 键盘**、**Void v2 / Void Elite / Virtuoso SE·XT·Max / HS80 Max·RGB 耳机**；赛睿 Aerox / Rival 3 鼠标、**Apex Pro TKL / Mini 无线键盘**、Arctis 1 / 7 / 7+ / 9 / Pro / Nova 3·5·7·Pro·Elite / **GameBuds & GameBuds X**；HyperX 飓风 Cloud II（HP & **Kingston**）/ III / Alpha / Flight 耳机与 **Pulsefire Haste** 鼠标；**ROCCAT Syn Max Air**；**AKG N9 Hybrid**；**外星人 AW920H / Pro 键盘** |
| **华硕 ASUS ROG & TUF / 联想 Lenovo / 微星 MSI / 酷冷至尊 Cooler Master** | 华硕 ROG **龙鳞 Harpe Ace Mini / OMNI 接收器** / 月刃 / 战刃鼠标、游侠 Scope RX TKL / Scope II 96 / Azoth / Claymore II / Falchion 键盘、**ROG Cetra Open Wireless / ROG Delta II / ROG Strix Go 2.4 / ROG Pelta 破风（2.4G）/ TUF H3 无线耳机**；联想 **拯救者 Legion M600 / M600s / M600s Qi**、**Legion M6X 系列（M6X S / SE / L）**、**M6X Pro / Pro 8K（2.4G）** 与 VoIP 耳机；**微星 VERSA 300 Elite / VERSA PRO / Clutch GM31 · GM41**；**酷冷至尊 MM712 / MM731** |
| **索尼 Sony / Jabra / Poly / Turtle Beach / Skullcandy / JBL / iKF / 音珀 EPOS / 水月雨 / 斐风 / 觅声 Misiom** | 索尼 **INZONE Buds / INZONE H9（初代）/ INZONE H9 II·H5·H6 Air** / PULSE 3D；**Jabra Link 380 / 390**；**Poly BT600**；**乌龟海岸 Stealth Pro II / 600 PC Gen 3 / 700 Gen 3 / Atlas Air**；**Skullcandy PLYR / 720**；JBL **Quantum 810 / 910**；**iKF（V11 Pro / V11 Pro 2.0 / King G / A30 幻影等）**；音珀 H3PRO；**水月雨 GM01 Pro**；斐风 HT6；**觅声 Misiom（白羊座 Pro / Aries Ultra / 阿尔法 Pro / 天蝎座）**；Audeze Maxwell |
| **樱桃 Cherry / 七彩虹 Colorful / 腹灵 FL-ESPORTS / 杜伽 / 高斯 / 狼途 LANGTU / 新盟 XINMENG / 珂芝 KZZI / 贱驴 / 维咖 WEIKAV / 首席玩家 / IQUNIX / Keychron / 洛斐 / NuPhy / Red Square / 八位堂** | **樱桃 MX 8.3 TKL / MX 3.0S Wireless**、**MW5500** 与 **XTRFY 无线鼠标**；**七彩虹青羽 98 Pro**；**腹灵 FL980 V2 Pro / FL980 V2 / FL980 V3 / CMK75 / CMK98 / FL750**；杜伽无线键盘；**高斯 XS75T / XS98T（2.4G） / GS3075T / GS3104T PRO / GS3108T PRO 旧版（2.4G）**；**狼途 T87 / T87 Ultra / T88 / LT95 (V2) / LT75 (Pro) / F88 / L99**；**新盟 XINMENG M87 Pro V2（2.4G）**；**珂芝 KZZI（K98 Pro / K75 V2 / I75 / Z75 / Z98 等）**；**贱驴 JamesDonkey**；**维咖 WEIKAV NUT75**；**首席玩家 1STPLAYER NEO108 V2**；IQUNIX 无线键鼠；**Keychron 渴创 M3（1K/4K/8K）全系鼠标**与无线键盘、洛斐 Flow Lite84 / Hyzen、**NuPhy WH80**、**Red Square Alumix TKL**、**八位堂 Retro 87 / Retro 108 / Ultimate 2** 及 VIA/QMK 电池键盘 |
| **达尔优 Dareu** | A3 无线耳机（2.4G，待实测） |
| **雷柏 Rapoo** | **aesco A83 Air**、**MT760 NL 星闪版 / MT760 / Mini / MT560 / MT550 / MT750 / VT7ULTRA NL**、**VT9 Air / VT9 Pro（1K & 4K V2M）/ VT1 Pro / VT3 Pro 一代全系**（2.4G/有线）与 **VT0 / VT0 MAX / VT0 Air MAX / VT3 V2 / VT3 MAX / VT3 MAX V2 / VT3S MAX (V2) / VT4 V2 / VT7 (Pro / MAX / Air MAX) V2 / VT9 MAX V2 / VT9 Pro V2 / VT9S Air MAX V2 二代全系**无线鼠标、V700DIY 无线键盘 |
| **漫步者 EDIFIER / 漫步者电竞 HECATE** | HECATE G5 MAX / V2 / 底座版 / G4 MAX / G3 MAX / G3 / G2 MAX / G2 MAX Standard / V5 MAX / V3 MAX / AIR3 无线耳机、GX03 ULTRA / GX05 大师版 / GX07 ULTRA 无线 TWS、G5M / G3M / G3M ULTRA / G2M 无线鼠标；花再 Halo Space / Evo Space 无线耳机与 TempoHub 键鼠（蓝牙耳机同步直读） |
| **ATK / VXE / VGN / 赛洛斯 Scyrox / 兰族 LAMZU / 忍者 Ninjutso / Pulsar / 影魔 WLmouse / 唯硕 / Arbiter / Sprime / 凯华 Kysona / Metapanda / Press Play** | ATK ZERO（2.4G / 有线）、ATK 烈空幻影 PHANTOM / **ATK 8K L0 / 8K M1**（8K 接收器）、ATK / VXE 蜻蜓 R1、F1、A9、X1、U2 Pro、V3 星闪、**VGN 蜻蜓 F1 V2 SE / F1 V5 Turbo+ / 3 MINI Turbo+** 及 **VGN 蜻蜓王 / Falcon 3 Extreme / 海妖 Siren V2 无线耳机**、**VGN N75 Pro / N75 V2 / V108 / V98 Pro V4 (1K / 8K / TIMI) / VXE75 V2** / **ATK A87 Ultra / A98 Ultra / V75X Ultra** 键盘；**赛洛斯 Scyrox**（2.4G/有线）；兰族 Maya X / Inca / Atlantis；忍者 **Sora V3** / Sora V2；Pulsar X2 / Xlite；影魔 Beast X；**唯硕 OGM 8K**；**Arbiter Studio Akitsu 系列**；**Sprime PM1**；**Kysona Chimera V2**；**Metapanda M6 8K**；**Press Play ICARUS V2**；G-Wolves / VAXEE / NZXT / Hitscan / Glorious / Endgame Gear / 扎品 Z1 Pro·Z2 |
| **迈从 MCHOSE** | A7（含 A7 V3 Ultra+） / M7 / L7 / G3 / G7 / G7 MAX / A5 / K5 / R7 等无线鼠标；G87 V3 / K87 V3 / G98 V3 / K99 V3 / G87 V2 / G75 V2 / K87S / X75 / Z75 及磁轴机械键盘；**G9 Pro / R9 / X9** / V9 / V9 Pro / V9 Turbo / V9 Pro 2 / S9 等无线耳机 |
| **凌豹 LEOBOG / 狼蛛 AULA / WOB / PMO / 艾酷 Akko / 魔极客 MonsGeek** | 凌豹 Hi75C Pro / Hi98 Pro / Hi87 Pro / Hi8 / AMG65 键盘与 M9 / M9 Pro / GM2 / LB-M1Pro 鼠标；狼蛛 **G9 无线耳机**、**HERO 68 XS 磁轴键盘**、**SC580 / SC900 Pro / 昆仑 X5 Ultra / 昆仑 L5 Ultra / A7Pro 无线鼠标**、**X9 Ultra**、**F98Pro V3 / F87 Pro V2**（F87ProV2D 2.4G 接收器仅手动查电）/ F75 / F87 / F99；WOB Rainy75 / Rainy75 V2 / Zen65 / Rainy S1；**PMO Aurora80 / WAVE 75 / PMO 80 / P75**；艾酷 Akko **V9 Ultra / V9 Dash Pro / Air 01** 与魔极客 MonsGeek 三模键盘（含 FUN60 Pro） |
| **京东京造 JD Jingzao** | JZ M5（2.4G） |
| **小米 Xiaomi / 瓦尔基里 VALKYRIE / 仁魔 RAWM / CHAOS / 前行者 EWEADN / 达摩鲨 / 多彩 / 英菲克 / 黑爵 / 达尔优 / 红龙 / 宜丽客 / Niceboy / Fantech** | **Xiaomi Wireless Mouse 4 Pro / Xiaomi Mouse X1**；**瓦尔基里 VK75 / VK99 / VK99 Pro 键盘与 VK M3 Pro / M3 Lite / M3 / M1 / M2 / M5 / M7 Pro 全系鼠标**；**仁魔 RAWM SA-MH01 / MH01 Pro / SH01 / ES21 全系**；**CHAOS M1 / M1 PRO / M2 PRO / M3 PRO**；**前行者 A5 / A5 Pro / A5 Ultra / Smart875 / X23 Pro / X23 SE / S9 系列（含 2.4G 与有线及 `103D` 批次）/ H2**；达摩鲨 M3 V2（8K 接收器）/ M3 / M3S / M2 / M5 / N3 / N5；**多彩 M618XSD / M800 Pro / M900 Pro+**；**英菲克 IN10 / In9 Pro / IN7 Pro / KP 8K / M9（2.4G）全系**、**Fenglingdu A7S（BYKC6239 接收器）**；黑爵 **AJ199 / AJ159NL P 星闪** / AJ179 / AK820 / **AK992**；**达尔优 A98 / A955 / A950** / A900；红龙 **M690 PRO / K1NG M999** / M991 / M918；**宜丽客 BlueLED**；**西伯利亚 K03S（2.4G / 超竞版 / Wireless 7.1）/ CROCIRIS X7 / X7 Pro Max / Ultra Max / DARKRIM SHADOW / Zebronics**；**Niceboy MW400 / Fantech Raigor III** |
| **戴记严选 GM3323D / GM3324D Pro** | 2.4G 接收器，电量按 10% 分档显示 |
| **机械师 Machenike / 雷神 ThundeRobot / 因科特 INCOTT / 攻击鲨 Attack Shark / 血手幽灵 Bloody / RK & Bytech 916** | 机械师 L8 MAX / **L7 Arctic · L7 Mix**、雷神 **ML903 星闪版** / ML7 (2.4G) / ML9 mini / X7s Pro·Max·Ultra；因科特 **G23 Pro** / G23 / G24 / Ghero / Zero；攻击鲨 G3 Pro / X11 / X3 / **X3 Max** / X6 / R1；血手幽灵 SG5 Pro 8K；**RK（Royal Kludge）/ ROYALAXE（御斧）R65 / RK987 / R87 Pro V2（2.4G）/ **ROYALAXE R87（25A7:2420）** / R98Pro V2 / M87**与 Bytech 916 平台键盘（VGN V98Pro V3 / V87 V2 / V108、GravaStar 等） |
| **LunaFury** | LUNA33 EVO（2.4G，社区实测） |
| **由刃 / 赛洛斯 / 雷柏 / ATK / VGN** | 破荒零 PONG ZERO、V12L / V12M / V12L Ultra / V12M Ultra / V6S / V8s / V10 / LX08、VT3S V2 / VT7S V2 / VT6 MAX 和多款 Air MAX V2、ATK 8K M、F1 V3 皮卡丘版（2.4G / 有线）、Falcon 3 Extreme+。部分新增连接方式待实测 |
| **竹林鸟 ZhuAudio** | ZG4 无线耳机（2.4G） |
| **iLovbee / 弱水时砂 / 北通** | B75pro、iLovbee B98（2.4G）键盘、浩天使耳机（左耳、右耳和充电仓分项电量）、鲲鹏 40 KP40A 手柄 |
| **图阁 TOGAR / 惠普 HP** | **图阁 T9 / T9 2.0 / T9-TFT / T9 RGB** 键盘（有线）、**惠普工程师 1** 鼠标（2.4G） |
| **飞智 冰原狼 3** | 2.4G 和 USB 有线 DInput 模式，待真机复测 |
| **无线手柄与通用蓝牙外设** | **动感指尖 Leadjoy 天剑 Pro / 光剑 Plus（2.4G）**、**飞智**黑武士 2/3/4/5 Pro · 八爪鱼 3/4/5/6 · 冰原狼 2/4、**盖世小鸡 超新星 Super Nova / 魔蛛 Pro / 风行者 2 Cyclone 2 / 启明星 2 Nova 2 Lite / G7 Pro / G7 Pro 8K PC《仁王 3》版**、**北通鲲鹏 KP40D / 鲲鹏系列**（均已支持 2.4G 私有协议电量）、**索尼 PlayStation DualSense / Edge（PS5 有线+蓝牙）& DualShock 4（PS4 有线+蓝牙+官方无线适配器）**、**NVIDIA SHIELD**、**Amazon Luna**、**SInput（ProGCC 等）**、Xbox / XInput 生态、八位堂 8BitDo、任天堂 Switch Pro / Joy-Con、Steam 手柄；以及绝大多数蓝牙鼠标、键盘与耳机 |

详细型号清单与实机验证记录见 [docs/当前已支持外设清单.md](docs/当前已支持外设清单.md)。



## 开发者指南与技术架构

> 以下内容面向开发者或希望自行从源码编译的用户。

### 技术实现与极致轻量设计

- **纯原生零依赖**：后端协议引擎采用纯 C11，界面采用 Win32 + Direct2D / DirectWrite 轻量软件渲染（彻底避免常驻加载 D3D11 / GPU 驱动模块，同时对非输入窗口解绑 IME 防止输入法 DLL 注入）；无 Electron / Chromium / WebView2 / .NET / `libstdc++` 运行时依赖。
- **超小体积**：桌面主程序 `Octans.exe` 仅约 **1,000 KiB**，独立命令行工具 `octans-cli.exe` 仅约 **383 KiB**。
- **按需释放与零静态网络导入**：面板关闭后自动释放离屏缓冲并触发工作集回收；PE 导入表零网络 DLL 静态依赖，仅在检查或下载更新时按需动态加载 `winhttp.dll` 与 `bcrypt.dll` 并在完成后立即卸载。

### 目录结构

```text
core/       底层 HID / SetupDi 蓝牙 / XInput / cfgmgr32 热插拔（纯 C11）
engine/     多厂商无线协议引擎、编译期轻量表混淆、外部规则引擎与配置持久化（纯 C11）
ui/         原生 Win32 / Direct2D / DirectWrite 界面、液态渲染与托盘组件
app/        桌面主程序入口（单实例互斥、热插拔/休眠唤醒监听、后台工作线程）
cli/        独立无头命令行工具（支持 list --json、test-rule、probe --dump）
include/    后端与 UI 稳定 C ABI 头文件与版本定义
assets/     Octans 品牌视觉资产与多分辨率图标
installer/  Inno Setup 安装脚本与一键打包脚本
tests/      协议解析、扫描回放、协议表匹配、多端去重、ABI、设置布局、低电量通知与更新器测试（11641 项断言）
```

### 从源码构建

需要 Windows 10/11 与 LLVM-MinGW (UCRT) 工具链（打包安装程序需 Inno Setup 6）：

```powershell
# 一键编译命令行工具、运行 11641 项单元测试断言并构建 build\Octans.exe
powershell -ExecutionPolicy Bypass -File .\build.ps1

# 一键构建并打包为 Windows 安装程序（输出 dist\Octans-Setup-v2.1.28.exe）
powershell -ExecutionPolicy Bypass -File .\installer\package.ps1

# 单独编译并预览无硬件 UI Demo
powershell -ExecutionPolicy Bypass -File .\ui\build_ui.ps1
.\build\octans_ui_demo.exe
```



## 开源协议与品牌声明

- **源代码许可**：本项目源代码遵循 [GNU General Public License v3.0 (GPL-3.0-only)](LICENSE) 协议开源。任何基于本项目的修改或再分发均须以同等 GPL-3.0 协议公开全部源代码。
- **品牌与美术资产保留**：`Octans` 名称、Logo、Wordmark、应用图标及截图资产（`assets/` 目录下的全部品牌视觉资产）**不适用 GPL-3.0 协议，保留所有权利**，详见 [TRADEMARK.md](TRADEMARK.md)。任何二次分发或衍生作品须移除并替换为独立名称与图标。
- **版权与商业授权**：版权归原作者 `s0ng1v` 所有，如需非 GPL 商业授权请联系作者。



## 社区交流

本项目首发并推荐于 **[LINUX DO](https://linux.do)** 社区，认可并感谢 LINUX DO 社区真诚、友善、专业的开源交流氛围。欢迎前往社区讨论交流，或在 GitHub Issues 反馈新设备适配需求。
