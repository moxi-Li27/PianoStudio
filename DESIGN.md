# PianoStudio 视觉与交互设计规范（DESIGN.md）

> 本文件是 PianoStudio 全部界面（自由弹奏、识谱练耳、课程练曲、瀑布流、乐理速查、抽屉、向导、设置弹窗）的视觉真源。
> 颜色、几何与装饰开关的**唯一代码真源**是 [`src/qt/theme_spec.h`](src/qt/theme_spec.h) 中的 `kThemeSpecs`；本文件描述设计意图与验收口径，两者必须同步。

---

## 1. 美学定位

PianoStudio 提供 **2 种风格 × 2 种明暗 = 4 套内置主题**，可在顶栏「外观」中一键热切换：

| 风格 | 浅色 | 深色 | 气质 |
| :--- | :--- | :--- | :--- |
| **高雅黑白**（Concert） | `ConcertLight` | `ConcertDark` | 施坦威 / 亨勒乐谱出版物式的克制高级感：象牙白纸谱、墨黑文字、温润留白；界面隐身，乐谱与琴键是唯一主角。 |
| **工业科幻**（Industrial） | `IndustrialLight` | `IndustrialDark` | 去黄版“终末地”极致黑白银：0–2px 锐角、关键容器局部 45° 切角与四角 ⌜⌝ 校准角标、低 α 结构网格；仅录音 / 错误告警保留单点警示红。 |

设计铁律：

1. **去金、去霓虹、去彩色 Emoji**：不再使用旧香槟黄铜金；工业风严格黑白银单色。
2. **反色激活态**：所有选中/激活控件统一使用 `accentBg` 底 + `accentFg` 字，不再用金色描边或低对比浅色块。
3. **唯一彩色告警**：仅录音中、错音/错误反馈、最差小节、热力高值、警告 Toast 和排查失败使用 `danger` 红；可在「外观」里关闭为纯黑白（关闭时 `danger→accentBg`）。
4. **主顶栏保持 42px、不增加按钮**：外观入口替换旧 ☀/☾ 按钮；不把 WASAPI / ASIO / SF2 / CLAP 等底层术语放回主顶栏。
5. **五线谱优先**：任何主题下谱面不画背景网格、噪点、纹理或阴影；谱线墨色对比度 ≥ 8:1。
6. **克制留白**：沿用 8px 基础栅格（4 / 8 / 12 / 16 / 20 / 24px）；不使用 QGraphicsEffect、阴影模糊、大圆角发光。

---

## 2. 主题引擎

| 模块 | 职责 |
| :--- | :--- |
| `src/qt/theme_spec.h` | **Qt-free**：`UiTheme` 四值枚举、完整 `ThemeSpecData` 表、style/mode 组合、旧配置解析 `resolveStoredTheme`、对比度辅助。 |
| `src/qt/theme_tokens.h/.cpp` | Qt 运行时视图 `ThemeSpec`（`QColor` + 几何 + 开关，启动时一次物化并缓存）、`themeSpec()`、全局 QSS、应用 `QPalette`、单点红运行时解析。 |
| `src/qt/theme_manager.h/.cpp` | 单例状态机：应用 `qApp` 样式表/调色板、DWM 顶层标题栏、`themeChanged` 广播；不负责持久化。 |
| `src/qt/theme_chrome.h/.cpp` | `ChromeFrame`、45° 切角、⌜⌝ 角标、1px 结构网格、等宽读数绘制辅助；不定义调色板、不提供噪点/纹理 API。 |
| `src/qt/appearance_popover.h/.cpp` | 顶栏「外观」两行分段 + 单点警示红开关。 |

### 2.1 主题 ID 与旧配置兼容

```cpp
enum class UiTheme {
    ConcertDark = 0,   // 旧 settings.ini theme=0 (ObsidianDark)
    ConcertLight = 1,  // 旧 settings.ini theme=1 (ArchivalLight)
    IndustrialDark = 2,
    IndustrialLight = 3
};
```

`settings.ini`：

```ini
[UI]
themeStyle=concert        ; concert | industrial
themeMode=dark            ; dark | light
theme=0                   ; 旧版亮度镜像：dark=0, light=1
themeSchema=2
dangerAccent=true         ; 单点警示红开关
```

- 新键优先；损坏/缺省回退：style→Concert，mode→旧 `theme`（`1`=Light），旧 `theme` 其它值→ConcertDark。
- 用户切换后立即写盘；启动读取不写盘。
- `Ctrl+T` 只切换明暗、保留风格；风格由「外观」弹层选择。

---

## 3. 色彩令牌

> 下表与 `ThemeSpecData` 字段一一对应；`rgba` 中 alpha 为 0–1。`middleC` 只用于白键上的 C 标记，恒为深墨色；谱面/瀑布流中央 C 参考线使用 `accentBg`。

| Token | ConcertLight | ConcertDark | IndustrialLight | IndustrialDark |
|---|---|---|---|---|
| `bgCanvas` | `#F7F5F0` | `#0D0D0F` | `#E8EAEC` | `#0B0C0E` |
| `bgSurface` | `#FFFFFF` | `#161619` | `#F5F6F7` | `#141619` |
| `bgElevated` | `#FFFFFF` | `#1D1D21` | `#FBFCFC` | `#1B1E22` |
| `bgControl` | `#F0EDE6` | `#212125` | `#E3E6E9` | `#1F2327` |
| `bgControlHover` | `#E7E2D8` | `#2B2B30` | `#D8DDE2` | `#2A2F35` |
| `bgControlPressed` | `#DDD7CB` | `#19191D` | `#CAD0D6` | `#16191C` |
| `bgOverlayDim` | `rgba(24,24,27,.38)` | `rgba(6,6,10,.59)` | `rgba(15,17,20,.37)` | `rgba(4,5,6,.60)` |
| `textPrimary` | `#18181B` | `#F3F0E8` | `#0F1114` | `#F2F4F6` |
| `textSecondary` | `#55524C` | `#BDB8AD` | `#3E444B` | `#B4BCC5` |
| `textMuted` | `#706B63` | `#8C887F` | `#5F6872` | `#7F8892` |
| `borderHairline` | `#E4E0D8` | `#26262A` | `#C5CBD3` | `#2A2F36` |
| `borderStrong` | `#C9C2B5` | `#3A3A40` | `#8E98A3` | `#454C55` |
| `gridLine` | transparent | transparent | `rgba(15,17,20,.10)` | `rgba(242,244,246,.08)` |
| `accentBg` | `#18181B` | `#F3F0E8` | `#0F1114` | `#F2F4F6` |
| `accentFg` | `#FFFFFF` | `#0D0D0F` | `#F5F6F7` | `#0B0C0E` |
| `accentSoft` | `rgba(24,24,27,.08)` | `rgba(243,240,232,.10)` | `rgba(15,17,20,.09)` | `rgba(242,244,246,.10)` |
| `danger` | `#B42318` | `#E06C64` | `#B42318` | `#E06C64` |
| `dangerFg` | `#FFFFFF` | `#0D0D0F` | `#FFFFFF` | `#0B0C0E` |
| `handLeft` | `#3B4A55` | `#8FA6B4` | `#2A3036` | `#C9D1D8` |
| `handRight` | `#6A5440` | `#C4A986` | `#5A636C` | `#8E98A2` |
| `notePlayback` | `#6E665C` | `#B8B3A8` | `#646D76` | `#7A838C` |
| `scaleHint` | `rgba(24,24,27,.12)` | `rgba(243,240,232,.14)` | `rgba(15,17,20,.12)` | `rgba(242,244,246,.14)` |
| `waterfallBg` | `#FFFDF9` | `#111114` | `#F0F2F4` | `#101214` |
| `waterfallLane` | `rgba(24,24,27,.04)` | `rgba(243,240,232,.03)` | `rgba(15,17,20,.04)` | `rgba(242,244,246,.03)` |
| `waterfallNoteText` | `#FFFFFF` | `#0D0D0F` | `#F5F6F7` | `#0B0C0E` |
| `staffBg` | `#FFFDF9` | `#131316` | `#FBFCFC` | `#15171A` |
| `staffLine` | `#2B2926` | `#B8B3A7` | `#0F1114` | `#D8DDE2` |
| `staffClef` | `#1A1816` | `#F0ECE3` | `#0F1114` | `#F2F4F6` |
| `keyWhiteTop` | `#FFFFFF` | `#F5F2EB` | `#FFFFFF` | `#F7F8FA` |
| `keyWhiteBottom` | `#F2EFE8` | `#E7E2D8` | `#E9ECEF` | `#E2E5E9` |
| `keyWhiteBorder` | `#B7B1A5` | `#6B6863` | `#A5AEB8` | `#7A838D` |
| `keyWhiteLip` | `#C8C1B4` | `#B2ABA0` | `#C8CDD3` | `#B8BEC5` |
| `keyBlackTop` | `#2A2A30` | `#26262C` | `#24282D` | `#22262B` |
| `keyBlackBottom` | `#141418` | `#121216` | `#0D0F11` | `#0A0C0E` |
| `keyLabel` | `#5C5851` | `#5C5851` | `#485059` | `#4A525B` |
| `keyFelt` | `#7A1C2A` | `#5B1A22` | `#6B747D` | `#3B424A` |
| `middleC` | `#18181B` | `#18181B` | `#0F1114` | `#0F1114` |
| `keyCapBg` | `#18181B` | `#1F1E22` | `#0F1114` | `#1F2327` |
| `keyCapText` | `#FFFFFF` | `#F5F2EB` | `#F5F6F7` | `#F2F4F6` |

语义规则：

- 成功/在线/正确/命中：使用 `accentBg`，不再使用绿色。
- 错误/录音中/警告：仅 `danger`。关闭单点红后 `danger→accentBg`、`dangerFg→accentFg`。
- 热力图：低值 `handRight`，高值 `danger`，不再使用琥珀黄。
- 瀑布流音符文字统一 `waterfallNoteText`；自动播放音符保持不透明 `notePlayback`。

---

## 4. 几何与装饰开关

| Token | Concert | Industrial |
|---|---|---|
| `radiusControl` | 5 | 0 |
| `radiusPanel` | 6 | 2 |
| `radiusKey` | 2 | 0 |
| `chamferSize` | 0 | 10 |
| `borderWidth` | 1 | 1 |
| `showGridOverlay` | false | true |
| `showCornerBrackets` | false | true |
| `useMonoReadouts` | false | true |
| `sharpWaterfallNotes` | false | true |
| `showWaterfallLaneGuides` | true | false |
| `showWaterfallBursts` | true | false |

### 4.1 结构网格 / 切角 / 角标

- **允许网格**：主窗口背景（`ChromeFrame(Backdrop)`，可见于舞台四周 gutter）、抽屉外壳、向导与排查弹窗背景。网格固定 24px、1 设备像素、仅用 `gridLine`，只画静态背景；不使用位图纹理或逐帧重建。
- **允许切角 + ⌜⌝ 角标**：抽屉外壳（外侧角切角 + 四角角标）、向导卡片（切角；检测卡/读数卡加角标）、排查状态卡、和弦读数浮标。
- **禁止**：五线谱、瀑布流、键盘、图表/热力/曲线、顶栏、按钮/chips、Toggle、菜单、表单弹窗、Popover。它们只使用 0–2px / 4–6px 圆角与 1px 边。
- 切角用 `QPainterPath` 自绘，不用 QSS `border-image`/`setMask`；角标用 1px 直角短线，不用字体字符。`OverlayDrawer` 的点击命中用 `ChromeFrame::hitTest()`。
- 顶层 `Qt::Popup` 不做透明切角（避免无边框透明窗口风险），只使用圆角面板。

### 4.2 五线谱可读性红线

- `SheetMusicWidget`、`RollingScoreWidget`、`GrandStaffWidget`、`DrillStaffWidget`、`SymbolCanvasWidget` 强制纯色纸面：不读取 `showGridOverlay` / `showCornerBrackets`，不调用 `theme_chrome`，不加噪点/纹理/阴影。
- `RollingScoreWidget` 已删除装饰拍点虚线；小节线、拍计数尺、中央 C 功能参考线保留。
- 谱线/谱号对比度：`staffLine/staffBg` ≥ 8.87:1，`staffClef/staffBg` ≥ 15.73:1；浅色/深色主题均如此。
- `sheet_music_widget.cpp` 是受保护文件：**不新增功能、不增加行数**，只做 token 替换与页面圆角 `radiusPanel` 替换。

### 4.3 瀑布流

- GPU 仍是单次 `glDrawElements`、单 VBO/EBO；新增 `aPulse` 顶点属性与 `uCornerScale` / `uPulseColor` / `uPulseFg` uniform；不新增半透明层、不切回 CPU、不每帧重建几何。
- `sharpWaterfallNotes=true`（Industrial）时 `uCornerScale=0`，音符为锐利矩形；命中音符通过 `uPulseColor/uPulseFg` 实现高对比击键脉冲。
- Industrial 下关闭黑键轨道/八度线（`showWaterfallLaneGuides=false`）和半透明命中爆发（`showWaterfallBursts=false`），Pass 2 只保留文字与必要 HUD；小节/拍子时间线和中央 C 参考线保留。
- CPU 回退路径镜像同一语义、同一开关、同一半径/脉冲公式。
- 自动播放音符不透明；等待音符保持手色填充 + 脉冲边框。

### 4.4 键盘

- 完全 QPainter 自绘，不接 shader、不加网格/切角/角标。
- 工业风：平面键面、`radiusKey=0`、单色高对比激活（白键/光环用 `accentBg`，黑键使用 `keyCapText` 兜底可见）；Concert 保留微圆角、渐变、lip 与红酒呢绒条。
- 激活音名标签按填充亮度在 `keyLabel` / `accentFg` 间选择，避免浅色主题“白字白键”；`middleC` 用于白键 C 标记；PC 键帽使用 `keyCapBg/keyCapText`。
- 保留 `hitTest`/`geoms_` 与键位几何、动画物理；不改 88 键比例。

### 4.5 等宽读数

- `useMonoReadouts=true`（Industrial）时，`QLabel/QPushButton[readout="true"]` 与自绘读数使用 `"Cascadia Mono", "Consolas", "Courier New", monospace`；Concert 保持 UI 字体。
- 覆盖：顶栏 BPM/速度/录音时间、音频设置延迟/采样率/音量、硬件力度/踏板、练习统计 KPI、识谱指标、练习设置音量/偏移、插件延迟、键盘踏板/键帽。
- 只在高频 tick 中 `setText()`；状态颜色用动态 property，且仅在状态变化时 `unpolish/polish`。禁止每 tick `setStyleSheet`。

---

## 5. 组件与排版

- **主顶栏**：固定 42px；`QWidget#TopHeaderBar` 背景 `bgSurface` + 1px 底边；左侧模式分段、中部演奏控制、右侧连接钢琴 / `外观 ▾` / 全屏 / 设置。
- **外观弹层**：风格（高雅黑白 / 工业科幻）× 明暗（浅色 / 深色）两行分段 + 单点警示红开关 + `Ctrl+T` 提示；选择后立即生效并持久化，保持弹层打开便于组合。
- **按钮**：主按钮/激活 chip/激活分段统一 `accentBg/accentFg`；普通按钮 `bgControl` + `borderHairline`；`danger` 按钮仅用于录音/危险操作；禁用态 `textMuted`。
- **字号阶梯**：和弦主符号 26px Bold；页面标题 16–17px；卡片标题 13–14px；正文/按钮 12–13px；Caption 11–12px；读数等宽 11–20px。字体族：`"Microsoft YaHei UI", "Segoe UI", sans-serif`。
- **背景**：`QDialog`/`QMainWindow` 使用 `bgCanvas`；卡片 `bgElevated` + 1px 边；Popover `bgElevated` + 1px 边；抽屉外壳 `bgSurface`。
- **全局 QSS**：由 `ThemeManager` 设置到 `qApp`，覆盖 `QToolTip / QProgressBar / QListWidget / QMenu / QComboBox / QScrollBar / QSlider / QSpinBox / QLineEdit / QPushButton / QLabel` 等；各对话框不再复制整份全局样式表。
- **DWM 标题栏**：`ThemeManager` 为所有顶层窗口设置深色模式、caption 色与标题文字色；切换主题后立即刷新，原生文件对话框与 CLAP 插件自绘区不在可控范围。
- **颜色/字体之外的动画**：保留 Toggle 140ms、抽屉 175ms 等既有节奏；不新增发光、模糊或弹跳。
- **图标**：UI 文案不使用彩色 Emoji；使用单色几何符号（▶ ■ ● ↺ ↻ ✕ ✓ ◀ ▸ ♯ ♭ ♮ 等）或纯文字。

---

## 6. 对比度与验收口径

- 文字/标签：≥ 4.5:1；图形（手色、谱线、谱号、按键、进度）：≥ 3.0:1。
- 当前四套主题实测最低值：`textPrimary` 14.75、`textSecondary` 7.15、`textMuted` 4.65、`accentFg/accentBg` 17.05、`danger` 5.45、`dangerFg/danger` 6.01、注音标签 4.86、谱线 8.87、谱号 15.73、键名 5.48、中央 C 15.85、键帽 14.34。
- Industrial 非 `danger` 不透明 token 最大通道差 21（≤24）；不含黄/彩噪。
- 自动化校验见 `tests/test_theme_spec.cpp`、`tests/test_theme_tokens.cpp`；视觉与性能验收见 `docs/perf_baseline.md` 及任务报告。
