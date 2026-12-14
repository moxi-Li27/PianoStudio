# Handoff：PianoStudio 四主题 UI 重设计

- **交接日期**：2026-12-14
- **交接人**：DeepSeek agent（lead）
- **接收人**：项目负责人 / 后续维护者
- **状态**：实现完成；本地分支已提交；MSYS2 构建与测试通过；**待 owner 审查、MSVC CI、合并**
- **分支**：`agent/ui-theme-redesign`
- **基线**：本地 `main` @ `0e9e159`（与已知 `origin/main` 相同）
- **改前备份**：`D:\piano_backup_20261214-222401`（1621 文件 / 242,547,516 字节，逐文件核对）
- **关键文档**：[DESIGN.md](../../DESIGN.md)、[README.md](../../README.md)、[perf_baseline.md](../perf_baseline.md)、[REQUIREMENTS.md](../../REQUIREMENTS.md)

> ⚠️ 本分支**未 push、未打 tag、未改版本号、未改 `.github/`**。`git fetch origin` 因本机代理无法连接 GitHub 而失败，因此**尚未 rebase 到最新远端 main**；合并前请 owner 先 fetch/rebase。

---

## 1. 一句话结论

PianoStudio 已从旧的 2 主题（ObsidianDark / ArchivalLight + ElaWidgetTools 描述）迁移为 **“高雅黑白 × 工业科幻” 2 风格 × 2 明暗 = 4 套语义主题**；所有 Qt 界面、乐谱、瀑布流、抽屉、弹层与弹窗已统一到单一 token 真源，旧的香槟金/绿色/硬编码颜色/彩色 Emoji 已清理。MSYS2 干净构建 0 warning，CTest 44/44、Qt-free 43/43 通过；视觉与性能已实测，尚未验证 MSVC CI 和真实硬件/CLAP 音频路径。

---

## 2. 交付内容

### 2.1 四主题

| 风格 | 浅色 | 深色 | 特征 |
| :--- | :--- | :--- | :--- |
| **高雅黑白**（Concert） | `ConcertLight` | `ConcertDark` | 象牙纸谱、墨黑字、温润留白；圆角 5–6px；无网格/切角；谱面与键盘是主角 |
| **工业科幻**（Industrial，去黄版） | `IndustrialLight` | `IndustrialDark` | 极致黑白银；0–2px 锐角；抽屉/向导/排查/和弦读数浮标局部 45° 切角 + ⌜⌝ 角标 + 24px 静态网格；等宽读数；仅保留单点警示红 |

- 枚举：`ConcertDark=0, ConcertLight=1, IndustrialDark=2, IndustrialLight=3`（[theme_spec.h](../../src/qt/theme_spec.h)）。
- **唯一颜色/几何真源**：`src/qt/theme_spec.h` 的 `kThemeSpecs`；Qt 运行时视图在 `theme_tokens.cpp`。
- **视觉规范**：[DESIGN.md](../../DESIGN.md)（token 表、几何/开关表、组件与排版、对比度验收）。
- **旧配置兼容**：`theme=0` → ConcertDark，`theme=1` → ConcertLight，其它 → ConcertDark；新键优先，缺省/损坏回退。

### 2.2 用户交互与持久化

- 顶栏原主题按钮 → **「外观 ▾」** 弹层：风格（高雅黑白/工业科幻）× 明暗（浅色/深色）+ **单点警示红**开关 + `Ctrl+T` 提示。
- `Ctrl+T` **只切明暗，保留风格**；风格由「外观」选择。
- 外观弹层为 `Qt::Popup`，主题切换时**保持打开**，便于连续组合；选择后立即生效、立即写盘。
- `settings.ini` 键：

```ini
[UI]
themeStyle=concert        ; concert | industrial
themeMode=dark            ; dark | light
theme=0                   ; 旧镜像：dark=0 / light=1
themeSchema=2
dangerAccent=true         ; 关闭后 danger→accentBg，dangerFg→accentFg
```

- 启动：`PianoMainWindow` 构造/`buildUi` 之前读取并应用；用户切换立即写盘；关闭时正常保存。
- 关闭单点红后，录音/错误/最差小节/热力高值/警告 Toast 等全部退为纯黑白对比；已验证练习统计热力图高值从红色变为 accent 色系。

### 2.3 旧视觉 / 旧 API 清理

- 全量移除 `ObsidianDark` / `ArchivalLight` / `DesignPalette` / `getPalette` / `accentBrass` / `statusRecord` / `statusOnline` / `feltCrimson` 等旧标识与旧 QSS。
- 移除整份本地 QSS、每 tick `setStyleSheet` 抖动；状态色改动态 property + 仅在变化时 repolish。
- 移除旧金色、绿色、琥珀热力；仅 `danger` 保留告警语义。
- 清理所有彩色 Emoji（保留单色几何符号 `▶ ■ ● ↺ ↻ ✕ ✓ ◀ ▸ ♯ ♭ ♮` 等）；工业风满足单色要求。
- 新增组合框下拉箭头资源：`resources/chevron-down-light.svg` / `chevron-down-dark.svg`（`{{comboArrow}}` token 按 `isDark` 选择）。
- DWM 标题栏：`ThemeManager` 为所有顶层窗口设置深色模式/caption/标题文字色；修复了浅色主题首次显示时标题栏仍为深色的问题（Show/WindowActivate + `QTimer::singleShot(0)` 重刷）。

### 2.4 结构装饰与乐谱/瀑布流约束

- **允许**切角/角标/网格：主窗口背景、抽屉外壳、向导卡、排查状态卡、和弦读数浮标。
- **禁止**：五线谱、瀑布流、键盘、图表/热力/曲线、顶栏、按钮/chips、Toggle、菜单、表单弹窗、Popover。
- `sheet_music_widget.cpp` 保持 **962 行**；只做 token 替换与 2 处页面圆角 `radiusPanel` 替换；谱面/滚谱/大谱表/识谱谱面不读取网格/角标开关、不调用 `theme_chrome`，无噪点/纹理/阴影。
- 瀑布流：仍单次 `glDrawElements` + 单 VBO/EBO；新增 `aPulse`（84→88B）与 `uCornerScale/uPulseColor/uPulseFg`；正 pulse 填充+边框、负 pulse 仅边框；CPU 回退镜像同一语义；Industrial 关闭 `showWaterfallLaneGuides` / `showWaterfallBursts`；自动播放不透明。
- 键盘：QPainter 自绘；工业风平面键 + 单色高对比激活；保留 `hitTest`/`geoms_`/88 键比例。

### 2.5 新增 / 重点文件

**新增**

- `src/qt/theme_spec.h`（Qt-free 真源）
- `src/qt/theme_tokens.h/.cpp`（Qt 运行时 `ThemeSpec`、QSS、`QPalette`、危险红解析）
- `src/qt/theme_manager.h/.cpp`（单例、应用主题、DWM、`themeChanged`）
- `src/qt/theme_chrome.h/.cpp`（`ChromeFrame`、切角、角标、静态网格、读数）
- `src/qt/appearance_popover.h/.cpp`（「外观」弹层）
- `tests/test_theme_spec.cpp`、`tests/test_theme_tokens.cpp`
- `resources/chevron-down-{light,dark}.svg`

**重点修改**

- `src/qt/main_window*`、`src/qt/piano_keyboard_widget.*`
- `src/qt/waterfall_gpu_canvas.*`、`waterfall_cpu_canvas.*`、`waterfall_page.*`
- `src/qt/sheet_music_widget.*`、`sheet_engraving.*`、`sheet_overlay_layer.*`、`rolling_score_widget.*`、`grand_staff_widget.*`、`drill_staff_widget.h`
- `src/qt/overlay_drawer.*`、`song_library_drawer.*`、`clips_notes_drawer.*`、`theory_guide_page.*`
- 各设置/统计/导入/录音/插件/编辑器/向导/排查对话框
- `CMakeLists.txt`、`tests/CMakeLists.txt`、`resources/app_resources.qrc`
- `DESIGN.md`、`README.md`、`REQUIREMENTS.md`、`docs/perf_baseline.md`、`docs/screenshots/*`（3 张）

---

## 3. 仓库状态与提交

**提交（按顺序）**

| 提交 | 内容 | 变更 |
|---|---|---|
| `81a5f2d` | `feat(theme): implement four-theme semantic UI redesign` | 75 files，+3628/−1086 |
| `4b4e414` | `docs(theme): document four themes, appearance menu and perf retest` | 7 files，+218/−93 |
| 本文件所随提交 | `docs(handoff): add four-theme UI redesign handoff` | 新增 1 文件 |

> 首个功能提交体量超过 AGENTS.md 建议的 ≤400 行：主题真源、旧 API 清理、全 UI 迁移与测试强耦合，拆成可独立构建的小提交需要临时兼容 shim，本次未强拆；如 owner 要求可后续整理。

**当前 worktree**

- 干净；仅有两个**原本就未跟踪**的条目：`AGENTS.md`、`docs/agents/`。**本分支未提交它们**。
- 无版本号 / `.github/` / CHANGELOG 改动；无用户数据或构建产物入库。
- 测试后已把 `settings.ini` 恢复为改前备份（当前仍是旧 `theme=0` 形态，不带新键），因此下次启动会走一遍旧配置兼容路径。
- 备份仍在 `D:\piano_backup_20261214-222401`。

**本地构建目录（均被 .gitignore 忽略）**

- `build/theme`：MSYS2 Release 干净构建 + CTest（最终验证用）
- `build/qtfree`：关闭 App/Qt 的 Qt-free 测试构建
- `build/perf_harness`：临时瀑布流性能 harness（**未入库**）
- `build_qt`：早期构建；`dist_qt/PianoStudio.exe` 为最终输出（来自 `build/theme` 干净重建）

---

## 4. 复现验证

### 4.1 构建与测试

```powershell
$env:PATH = "D:\msys64\ucrt64\bin;" + $env:PATH

# 1) 全量（MSYS2 Release）
cmake -S . -B build/theme -G Ninja -DCMAKE_BUILD_TYPE=Release -DPIANOSTUDIO_BUILD_TESTS=ON
cmake --build build/theme --clean-first --parallel
ctest --test-dir build/theme --output-on-failure

# 2) Qt-free
cmake -S . -B build/qtfree -G Ninja -DCMAKE_BUILD_TYPE=Release `
  -DPIANOSTUDIO_BUILD_APP=OFF -DPIANOSTUDIO_BUILD_TESTS=ON -DCMAKE_DISABLE_FIND_PACKAGE_Qt6=ON
cmake --build build/qtfree --parallel
ctest --test-dir build/qtfree --output-on-failure

# 3) 启动
.\dist_qt\PianoStudio.exe
```

- 本次最终结果：全量 **0 warning / 0 error**，CTest **44/44**；Qt-free **43/43**；新增 14 个 GTest 用例（`ThemeSpecTest` 9 + Qt 5）。
- 注意：`build/theme` 的 `_deps/soundtouch-extract` 是从 `build_qt/_deps` 复制来的，以跳过重新下载；新机器首次 configure 若网络可用会自动下载。若网络不可用，需预先准备 SoundTouch。

### 4.2 手动验收清单（建议 owner 按此复测）

| 项 | 操作 | 预期 |
| :--- | :--- | :--- |
| 四主题 | 顶栏「外观 ▾」→ 风格/明暗 4 组合 | 外观弹层保持打开；主界面即时换肤；标题栏明暗跟随 |
| 持久化 | 切到 IndustrialLight 后关闭再启动 | 仍为 IndustrialLight；`settings.ini` 含 `themeStyle=industrial`、`themeMode=light` |
| `Ctrl+T` | 任意主题按 `Ctrl+T` | 仅明暗切换、风格保留；抽屉打开时同样生效 |
| 旧配置 | 备份 `settings.ini`，只写 `theme=1`（不写新键）后启动 | 得到 ConcertLight；`theme=0` → ConcertDark |
| 单点红 | 关闭外观弹层「单点警示红」，打开练习统计/录音/错误状态 | 热力图高值变 accent 色系，红色告警消失 |
| 浅色标题栏 | ConcertLight / IndustrialLight | 原生标题栏变浅、标题文字可读 |
| 弹窗 | 音频设置、硬件设置、练习统计、插件管理、录音库、导入、向导 3 步、音频排查 | 无黑色残留、无未换肤控件；下拉框箭头可见 |
| 抽屉 | 曲库、乐理速查、片段书签（深/浅） | 网格/切角/角标仅出现在外壳；内容可滚动；关闭命中正常 |
| 谱面 | 五线谱/滚谱（深/浅）、大字谱表、识谱页 | 不出现网格/角标/噪点；谱线、音符、指法清晰；中央 C 参考线保留 |
| 瀑布流 | 深浅主题、GPU/CPU、Industrial/Concert | 单次 draw call 正常；Industrial 无轨道线/爆发；脉冲/等待反馈正常；自动播放不透明 |
| 最小宽度 | 缩到 1024×600 | 顶栏不重叠、按钮可达、无横向溢出 |
| 设置弹层 | 练琴设置、辅助弹层 | 开关/滑杆/chips 主题正确；弹层可滚动 |

### 4.3 已知视觉走查记录

已实机截图核对：四主题主界面、外观弹层（深/浅/红开关）、抽屉（曲库/乐理，深/浅）、双页谱（ConcertLight / IndustrialLight）、瀑布流（ConcertDark / IndustrialLight）、音频/硬件/统计/插件弹窗、向导 3 步、排查、练琴设置/辅助弹层、1024×600。

走查中发现并已修复：

1. 浅色主题原生标题栏仍深色 → DWM 重刷逻辑修复。
2. `QComboBox` 无下拉箭头 → 双明暗 SVG + `{{comboArrow}}` token。
3. 全局 `QProgressBar min-height: 10px` 撑高练习统计 8px 进度条 → 移除 min-height。
4. 界面残留彩色 Emoji → 全局清理为单色符号/纯文字。
5. 外观弹层切换主题时关闭 → 确认保持打开。

---

## 5. 性能验证（临时 harness，未入库）

- 位置：`build/perf_harness/`（被忽略；源码 `CMakeLists.txt` + `main.cpp` 均为本次临时编写）。
- 口径：`QOpenGLWidget` 默认 surface `swapInterval=0`、视口 `1360×620`、固定种子 `0x13579BDF`、2000 音符/88 键、预热 20 帧、连续 300 帧、校验 `renderedFrameCount()==300`。
- **注意**：样例为同种子同规模独立生成，**不是** Phase 1B 当时未入库的原始 fixture；用于同机同口径的回归/量级对比。

| 指标（开标签） | Phase 1B 基线 | IndustrialDark | IndustrialLight |
|---|---:|---:|---:|
| GPU Avg | 1.037 ms | **0.886 ms** | **0.866 ms** |
| GPU P99 | 1.694 ms | **1.576 ms** | **1.458 ms** |
| CPU Avg | 4.277 ms | **2.097 ms** | **2.086 ms** |
| CPU P99 | 5.703 ms | **3.624 ms** | **2.685 ms** |

- ConcertDark GPU：Avg 0.935 ms；P99 1.727 ms（较旧基线 +2%，与样例/测量波动同量级）。
- 结构核对：GPU 仍单 draw call；新增仅 1 个顶点属性（84→88B）+3 个 uniform；无新增半透明层；Industrial 减少轨道/爆发。
- 复跑命令：`build/perf_harness/build/waterfall_perf_harness.exe`（需 MSYS2/Qt 环境；输出即上表数据）。
- 完整数据与说明见 [perf_baseline.md](../perf_baseline.md) 第 6 节。

---

## 6. 需要 owner 重点审查

| 文件 / 区域 | 原因 |
|---|---|
| `src/qt/theme_manager.cpp` | 单例全局 QSS + `QPalette` + 顶层窗口 DWM；Show/WindowActivate 的 `QTimer::singleShot(0)` 重刷逻辑涉及窗口生命周期；多窗口/弹窗行为需实机确认 |
| `src/qt/theme_tokens.cpp` / `theme_tokens.h` | 全部 QSS、Palette、`comboArrow` token、`dangerAccent` 运行时切换；全局 QSS 可能影响未在本次视觉走查中逐页覆盖的控件 |
| `src/qt/theme_spec.h` | 颜色、几何、开关的唯一真源；修改任一 token 必须同步 `DESIGN.md` 与对比度测试 |
| `src/qt/waterfall_gpu_canvas.cpp` | 着色器/顶点布局/属性布局/单 draw call 约束；`aPulse` 语义（正=填充+边框，负=仅边框）；跨 GPU 驱动兼容性 |
| `src/qt/main_window.cpp` | `loadAppearanceSettings` 必须早于 `setupEngines`；`Ctrl+T` 仅切 mode；切换立即写盘；旧 `loadUserSettings` 不得重复套主题 |
| `src/qt/sheet_music_widget.cpp` | 保持 962 行；谱面红线（无网格/角标/噪点）；只允许 token 与 `radiusPanel` 类替换 |
| `src/qt/practice_stats_dialog.cpp` / `sight_reading_page.cpp` | 热力图危险色映射；识谱页仍有基于 palette 的 inline `setStyleSheet`（按主题刷新），后续改样式时注意不要漏刷新 |
| `tests/CMakeLists.txt` | Qt 测试 target 仅在 `TARGET Qt6::Gui` 存在时注册；Qt-free 配置下跳过；AUTOMOC 关闭；POST_BUILD 复制 Qt DLL |

**高冲突文件**：`CMakeLists.txt`、`tests/CMakeLists.txt`、`src/qt/main_window*`、`src/qt/theme_tokens.h`、`README.md`、`DESIGN.md`、`REQUIREMENTS.md`。

**任务卡冲突**：T002 声明占用 `REQUIREMENTS.md`/`README.md`/`DESIGN.md`；T003 声明占用 `tests/CMakeLists.txt`；本次已按用户指令与 AGENTS §7 文档同步修改它们。**未改 `docs/agents/TASKS.md`**；请 owner 在合并时协调/覆盖，并把本工作登记为新的 UI 任务。

---

## 7. 未完成 / 已知问题

1. **MSVC CI 未验证**：本机无 MSVC + Qt-MSVC；`.github/` 未改；需 owner push/PR 触发。
2. **未 fetch/rebase**：`git fetch origin` 因代理不可达失败；合并前以最新 `origin/main` 为准。
3. **真实硬件未测**：MIDI 电钢、WASAPI/ASIO 设备、真实录音、CLAP 插件及其自绘 UI 未在本次验证；CLAP 原生 UI 不受本主题控制。
4. **性能 harness 未入库**：数据可复现但脚本在 ignored 的 `build/perf_harness`，不是长期回归资产。
5. **提交体量**：功能提交超过 AGENTS ≤400 行建议，已在 §3 说明。
6. **文档/截图**：README 目前只展示 3 张（ConcertDark 主界面、ConcertLight 双页谱、ConcertDark 瀑布流）；未新增 Industrial 专用图。
7. **任务卡/CHANGELOG**：TASKS.md 未更新；T001 CHANGELOG 未做；T002/T003 的原有范围未完成。
8. **分支命名**：`agent/ui-theme-redesign` 未带任务 ID；如 owner 要按 `agent/T0xx-*` 规范，可在合并前改名。
9. **未跟踪文件**：`AGENTS.md`、`docs/agents/` 保持未跟踪，未纳入本分支。
10. **依赖**：未引入新第三方库；新增 2 个自有 SVG 资源仅用于下拉箭头。

---

## 8. 后续维护约定

- **新增/修改颜色**：只改 `theme_spec.h`；同步 `DESIGN.md` 的 token 表；更新 `test_theme_spec.cpp` 对比度断言与 `test_theme_tokens.cpp`（如涉及 QSS/Palette）。
- **新增 QSS token**：在 `theme_tokens.cpp` 的 `buildGlobalStyleSheet` 中先 `put()` 再使用 `{{token}}`；测试会检查是否存在未替换占位符。
- **不要**在 `src/qt` 其它文件里硬编码 hex / `QColor(r,g,b)`；透明 `QColor(0,0,0,0)` 是唯一例外。不要新增整份本地 QSS。
- **不要**每 tick `setStyleSheet`；用 property + 仅在状态变化时 `unpolish/polish`，或 `setText`。
- **不要**在 UI 文案加彩色 Emoji；使用单色几何符号或纯文字。
- **不要**把网格/切角/角标加到谱面、瀑布流、键盘、图表、表单、菜单、Popover；`ChromeFrame` 仅用于 Backdrop/DrawerShell/WizardCard/Readout。
- **不要**动 `sheet_music_widget.cpp` 的既有功能或增加行数；保持 962 行。
- **不要**改变瀑布流单 draw call/无额外半透明层的结构；新增视觉反馈优先扩展现有顶点/ uniform。
- 新弹窗：继承既有主题订阅模式（`ThemeManager::themeChanged` → `setTheme`），用 QSS token；不要复制全局样式表。
- DWM 标题栏统一由 `ThemeManager` 处理；不要在各窗口自行调用 `DwmSetWindowAttribute`（会与单例重刷打架）。
- 新增顶层窗口若出现标题栏色残留在浅色主题，检查 `ThemeManager` 的 Show/WindowActivate 过滤与重刷时序。

---

## 9. 建议的后续任务

1. **owner 审查 + push/PR**：重点看 §6；触发 MSVC CI，并验证 `--clean-first` 构建/测试。
2. **fetch/rebase** 到最新 `origin/main`，重新构建与 CTest 后合并。
3. **任务卡协调**：登记本工作为新任务；决定 T002/T003 的文档/测试归属；必要时把本分支重命名为 `agent/T0xx-theme-redesign`。
4. **T001 CHANGELOG**：补 v1.1.0/v1.1.1/v1.2.0 与本次主题改版说明。
5. **正式化性能 harness**（可选）：迁到 `tools/perf/` 或测试 target，固定 fixture 与基线阈值，纳入 `docs/perf_baseline.md` 回归流程。
6. **补齐 4 主题 README 截图**（含 Industrial 深/浅），或增加 `docs/screenshots/themes-*.png`。
7. **真机/CLAP 验证**：MIDI 电钢、WASAPI/ASIO、录音回放、CLAP 自绘窗口；如 CLAP UI 需要统一外观，另行评估。
8. **清理**：T002 完成后移除 `AGENTS.md`/`docs/agents/` 未跟踪状态或正式纳入版本库（由 owner 决定）。

---

## 10. 交接检查清单

- [ ] 阅读 [DESIGN.md](../../DESIGN.md) 与 `theme_spec.h`；确认 4 主题、唯一红、无网格谱面等红线
- [ ] 在本机复跑 `build/theme` 干净构建与 `ctest`（期望 0 warning，44/44）
- [ ] 触发 MSVC CI，确认两套编译器均通过
- [ ] 按 §4.2 手动验收清单抽查（至少：四主题、Ctrl+T、旧 theme=0/1、红开关、浅色标题栏、1024×600、一个弹窗、一个抽屉、谱面与瀑布流）
- [ ] 复核 §6 高冲突/高风险文件
- [ ] 协调 TASKS.md 的 T002/T003 范围冲突，登记新任务
- [ ] 确认不把 `AGENTS.md`、`docs/agents/`、`build_*/`、`dist_qt/`、`settings.ini` 带入合并提交
- [ ] fetch/rebase 后合并；本分支保持“已提交、测试通过、未 push”的交接状态即可

---

**交接联系人**：本会话 DeepSeek agent（lead）

**备份**：`D:\piano_backup_20261214-222401`（如需回滚，可在备份中取改前 `src/qt/` 与文档；用户数据原样未动）
