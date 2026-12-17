# PianoStudio

> **Native Windows C++20 + Qt 6 Ultra-Low-Latency Digital Piano Workstation & Interactive Learning Suite**
>
> 一款专为 Windows 打造的 **原生 C++20 超低延迟电钢琴工作台与系统化练琴软件**：将 **3ms 级低延迟音频桥接**、**五线谱与瀑布流双视图跟弹**、**视唱练耳与乐理速查**、**真声节拍器** 与 **MIDI 录音复盘** 融为一体。

---

## 界面预览 Screenshots

### 自由弹奏 · 高雅黑白深色（ConcertDark：矢量大谱表 + 实时和弦 + 音阶高亮 + 88 键键盘）
![PianoStudio 自由弹奏深色模式](docs/screenshots/free-play-dark.png)

### 整曲五线谱 · 高雅黑白浅色（ConcertLight：双页对开 · Bravura 出版级音符 + 指法 + 自动休止符）
![PianoStudio 双页五线谱浅色纸谱模式](docs/screenshots/sheet-music-light.png)

### 课程练曲 · 瀑布流跟弹（四套主题 · 等待模式 + 指法 + 变速 + A–B 循环）
![PianoStudio 瀑布流跟弹模式](docs/screenshots/waterfall-dark.png)

---

## 核心特性 Highlights

### 1. 超低延迟原生音频与全品牌硬件兼容
- **独立纯 C++20 实时音频/MIDI 线程**：音频与 MIDI 引擎完全独立于 UI 线程，支持 **WASAPI 共享（低延迟）**、**WASAPI 独占（~3ms）**、**ASIO（如 ASIO4ALL v2）** 三种驱动实时切换。
- **全品牌 USB-MIDI 即插即用与自动热插拔重连**：自动识别 **Yamaha、Roland、Kawai、Casio、Korg、Nord、Arturia、M-Audio、Akai、Studiologic** 等标准 USB-MIDI 电钢琴与键盘，支持先开软件后开琴自动重连；无琴时自动开启 **电脑键盘模拟弹琴**（提供「三排 21 键自然排 / AutoPiano 标准 61 键 / 编曲 DAW 仿真排」3 套经典键位切换）。
- **多 `.sf2` 音色库下拉切换 + 3 种内置音色**：自动扫描 `soundfonts/` 全部 `.sf2` 采样库一键切换，无 `.sf2` 时亦可直接切换内置 **温暖三角钢琴 / 复古电钢琴 (Rhodes) / 音乐厅管风琴**。
- **三种音源监听模式**（覆盖所有耳机接线习惯）：

| 音源模式 | 耳机插在哪里 | 适用场景与工作原理 |
| :--- | :--- | :--- |
| **电钢 USB 原声直通** | 耳机插在 **电脑** 上 | 低延迟 WASAPI 采集电钢 USB 音频 / 3.5mm 线路输入直通电脑耳机，100% 保留电钢自带音色，同时混入电脑节拍器；支持手动指定任意线路输入设备。 |
| **电脑本地音色 (.sf2)** | 耳机插在 **电脑** 上 | 仅需一根普通 USB-MIDI 线即可通用所有品牌电钢/MIDI 键盘；支持自动加载 `soundfonts/` 下的 `.sf2` 真实大三角采样库，无 `.sf2` 时自动启用内置温暖钢琴引擎。 |
| **耳机直插钢琴（静默伴学）** | 耳机直接插在 **电钢琴** 上 | 实时按键在电脑端自动静音（彻底避免电脑回声与延迟叠加），全屏看谱/瀑布流/识谱刷题照常响应，单手伴奏/示范/录音回放通过 USB-MIDI Out 回传给电钢发声。 |

### 2. 系统化钢琴学习工作台
- **自由弹奏（Free Play）**：实时矢量大谱表（内置 Steinberg `Bravura` SMuFL 出版级音乐字体）、实时和弦与转位识别、13 种常用调式音阶高亮防错键、左右手力度均衡仪、真实纵横比（`6.0:1`）居中 88 键键盘。
- **识谱练耳三合一（Sight Reading & Ear Training）**：
  - `看谱认音`（Lv.1–Lv.5，错音同屏标注、3 秒卡壳脉冲提示、薄弱音自适应强化）
  - `听音摸键`（Lv.1–Lv.4 单音/音程/三和弦听辨）
  - `节奏打拍`（Lv.1–Lv.3 精准节拍器跟随与 ms 级误差评估）
- **课程练曲与双视图跟弹（Curriculum & Practice）**：
  - 内置 **三册 15 课** 零基础阶梯课程（公版经典 + 原创阶梯练习曲），配套星级进度记录与每日有效练琴时长统计。
  - **瀑布流 / 整曲五线谱一键切换**：整曲视图采用纸质竖版排版，超过 1 页自动左右**双页对开**，支持每行真实调号 `♯`/`♭` 与自动还原号 `♮`、跨小节延音弧线 Tie、强弱记号 `pp–ff`、连梁、自动补全休止符、反复记号 `||:`/`:||` 与 `1.`/`2.` 跳房子自动回跳、自由缩放、点选小节跳转与错音标红。
  - **练琴成长报告 & 88 键薄弱音区热力图**：自动记录最近 7 天每日练琴时长柱状图、三册课程星级进度与高频易错音区热力分布。
  - **核心练琴工具**：等待模式（按对才走）、单手拆分自动伴奏、全曲示范、25%–125% 变速、A–B 循环与自动渐进提速、智能跟速伴奏、1 小节预备拍倒计时、流畅模式抢拍/拖拍提示、难点小节一键循环。
  - **开放曲库导入**：支持拖拽或批量导入外部 `.mid` / `.midi` / `.musicxml` / `.xml` / `.mxl` 乐谱或整套教材文件夹至 `songs/` 自动归类。
- **互动乐理速查（Music Theory Guide）**：6 大类 30+ 矢量乐理卡片，支持出声示范、调号高亮 88 键、实时 `pp–ff` 力度分层仪表。
- **极简真声节拍器 & 录音库复盘**：5 种音色（默认拟真原木 `Realistic`）、34 档经典速度 + 自定义 BPM、`1/1–12/8` 拍号；一键录音、回放、导出 `.mid`，并可在 `录音库 ▾` 一键将历史录音转成整曲五线谱/瀑布流复盘。
- **四主题视觉系统**：高雅黑白（`ConcertLight` / `ConcertDark`）× 去黄工业黑白（`IndustrialLight` / `IndustrialDark`）；顶栏「外观」切换“风格 × 明暗”，`Ctrl+T` 只切换浅色/深色并保留当前风格；工业风支持单点警示红开关、45° 切角与校准角标、等宽读数；`藏键盘` 纯乐谱模式、`踏板翻页`、`F11` 全屏、设置全自动记忆。

---

## 常用快捷键 Shortcuts

| 快捷键 | 功能 |
| :--- | :--- |
| `Space` | 开关节拍器 |
| `Enter` | 课程页：播放 / 暂停 |
| `R` | 课程页：回到起点 |
| `V` | 课程页：切换瀑布流 / 整曲五线谱 |
| `←` / `→` | 课程页：上一小节 / 下一小节 |
| `PageUp` / `PageDown` | 整曲五线谱：上一页 / 下一页（也支持开启「踏板翻页」） |
| `Ctrl + R` | 开始 / 停止录音 |
| `Ctrl + O` | 加载自定义 `.sf2` 钢琴音色库 |
| `Ctrl + T` | 切换当前风格的浅色 / 深色（保留风格；风格在顶栏「外观」中切换） |
| `F11` / `Esc` | 进入 / 退出全屏专注模式 |

---

## 安装与从源码编译 Build from Source (Windows)

### 方式一：直接下载预编译版（推荐普通用户）
前往本仓库的 **Releases** 页面下载最新压缩包，解压后双击 `PianoStudio.exe` 即可运行（无需安装运行库）。

> **可选真钢琴采样音色库（.sf2）**：  
> 为控制仓库体积，大型 `.sf2` 音色库不随 Git 源码提交。即使不放置 `.sf2`，程序也会使用内置温暖钢琴引擎正常发声；若希望获得更逼真的音乐厅大三角音色，可将任意免费开源 `.sf2`（如 *Abbey Road Steinway Model D*、*Salamander Grand Piano SF2*）放入 `soundfonts/` 目录或直接拖入软件窗口即可自动加载。

### 方式二：使用 MSYS2 UCRT64 从源码编译
1. 安装 [MSYS2](https://www.msys2.org/)（默认 `C:\msys64` 或 `D:\msys64`，其他路径可设置环境变量 `MSYS2_DIR`）。
2. 打开 **MSYS2 UCRT64** 终端，安装编译依赖：
   ```bash
   pacman -S --needed \
     mingw-w64-ucrt-x86_64-gcc \
     mingw-w64-ucrt-x86_64-cmake \
     mingw-w64-ucrt-x86_64-ninja \
     mingw-w64-ucrt-x86_64-qt6-base \
     mingw-w64-ucrt-x86_64-qt6-svg \
     mingw-w64-ucrt-x86_64-zlib
   ```
3. 克隆本仓库并在项目根目录双击或运行：
   ```bat
   build_qt.bat
   ```
4. 编译完成后，独立可运行程序及 Qt 6 运行时 DLL 将自动打包输出至 `dist_qt\PianoStudio.exe`。

---

## 目录结构 Project Structure

```text
PianoStudio/
├── CMakeLists.txt           # CMake + Qt 6 构建配置（仅公共模块，无私有依赖）
├── build_qt.bat             # Windows MSYS2 UCRT64 一键编译与 DLL 打包脚本
├── DESIGN.md                # 视觉与配色设计规范
├── REQUIREMENTS.md          # 产品需求与迭代路线图
├── src/
│   ├── audio_engine.*       # 纯 C++20 WASAPI 共享/独占、ASIO、线路采集、5 音色节拍器
│   ├── midi_input.*         # WinMM 多品牌 USB-MIDI 输入/输出与 88 键状态
│   ├── synth_engine.*       # SoundFont 2 (.sf2) 解析采样器 + 内置钢琴合成器
│   ├── music_theory.*       # 乐理推导、和弦识别、调式音阶预设
│   ├── recorder.*           # QPC 高精度 MIDI 录音/回放与标准 .mid 导出
│   ├── song_library.*       # 三册阶梯课程、MIDI & MusicXML (.mxl) 解析器
│   └── qt/                  # Qt 6 界面、四主题引擎、双页矢量乐谱与瀑布流渲染器
├── resources/               # 应用图标与 Steinberg Bravura SMuFL 音乐字体
├── third_party/             # miniz、CLAP 头文件、音频解码器、SoundTouch (LGPL，动态链接)
├── soundfonts/              # 放置可选 .sf2 钢琴音色库
├── songs/                   # 放置自定义 .mid / .musicxml / .mxl 教材与曲谱
└── recordings/              # 保存的 MIDI 演奏录音
```

---

## 开源协议与致谢 License & Acknowledgements

- 本项目主体源码采用 **[MIT License](LICENSE)** 开源。
- 本项目由作者主导需求规划、交互打磨与真琴实测，携手 **Google Antigravity**（AI 编程助手）协同编写与迭代完成。
- 界面框架基于 **[Qt 6](https://www.qt.io/)**（LGPLv3，二进制分发采用动态链接），仅使用公共模块，不依赖 Qt 私有模块或 ElaWidgetTools。
- 乐谱符号字体采用 Steinberg **[Bravura](https://github.com/steinbergmedia/bravura)**（SIL OFL 1.1）。

欢迎提交 Issue 或 Pull Request，一起把开源练琴工具做得更好用！
