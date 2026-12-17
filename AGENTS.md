# AGENTS.md — PianoStudio 全体 Agent 规则

> 本文件对**所有** agent 始终生效。可能有多个 agent 同时开发本仓库，务必遵守“协作与隔离”一节。
> 每次任务的逐步清单见 [docs/agents/AGENT_CHECKLIST.md](docs/agents/AGENT_CHECKLIST.md)，任务分配见 [docs/agents/TASKS.md](docs/agents/TASKS.md)。

---

## 0. 最高优先级（违反任一条 = 任务失败）

1. **只做分配给你的任务**。不在任务范围内的改进写进最终报告的“建议”里，不要顺手实现。
2. **不改版本号、不打 tag、不 `git push`、不发布**（`CMakeLists.txt` 的 `project(... VERSION ...)`、`git tag`、release zip）。这些只由项目负责人执行。
3. **不改 `.github/workflows/`**，除非任务明确要求。
4. **不删除/覆盖用户数据**：`songs/`、`recordings/`、`soundfonts/*.sf2`、`settings.ini`、`lesson_progress.txt`。
5. **不提交未通过构建或测试的代码**。“写完了但没跑”不算完成。
6. **不确定就停下来问**，不要猜测需求、不要发明用户偏好。

---

## 1. 项目速览

- 产品定位：面向**钢琴初学者到进阶练习者**的 Windows 低延迟练琴工作台（见 [REQUIREMENTS.md](REQUIREMENTS.md)）。新功能必须能对应到该文档的目标用户与路线图；对应不上的，先提议、不实现。
- 技术栈：C++20 + Qt 6 Widgets + CMake/Ninja；GoogleTest；Windows 10/11 x64。
- 设计规范：颜色/字号/间距等一律取自 [DESIGN.md](DESIGN.md) 与 `src/qt/theme_tokens.h`，禁止硬编码新颜色。

### 模块地图

| 目录 / 文件 | 职责 | 线程 |
| :--- | :--- | :--- |
| `src/audio_*.cpp/.h`, `src/synth_engine.*`, `src/sf2_loader.*` | 音频驱动（WASAPI/ASIO）、合成器 | **实时音频线程** |
| `src/midi_input.*`, `src/hardware_expression.*` | MIDI 输入、力度曲线、踏板 | MIDI 线程 |
| `src/accompaniment/` | 伴奏音轨解码、变速、播放 | 实时 + 后台解码 |
| `src/plugins/`（含 `clap/`） | CLAP 插件宿主、SynthRouter | 实时 + UI |
| `src/practice_*.*`, `src/music_theory.*`, `src/sight_reading_mastery.*`, `src/song_library.*`, `src/recorder.*`, `src/*_parser.cpp` | 纯逻辑核心（**不得依赖 Qt Widgets**） | 任意 |
| `src/qt/` | 全部界面 | UI 线程 |
| `third_party/` | 第三方代码（**只读**，见 §5） | — |
| `tests/` | GoogleTest 单元测试 | — |

### 高冲突文件（同一时间只允许一个 agent 修改）

`CMakeLists.txt`、`tests/CMakeLists.txt`、`src/qt/main_window*.cpp/.h`、`src/audio_engine.h`、`src/synth_engine.h`、`src/qt/theme_tokens.h`、`THIRD_PARTY_LICENSES.md`、`README.md`。
修改它们前，必须确认 [TASKS.md](docs/agents/TASKS.md) 中你的任务已声明这些文件；改动保持**最小、追加式**，不要重排或格式化无关行。

---

## 2. 构建与测试

环境：Windows PowerShell 5.1（不是 bash，不要用 `&&`）；MSYS2 UCRT64 位于 `D:\msys64`。

```powershell
# 在你自己的工作副本根目录执行；构建目录名带上任务 ID，避免与他人冲突
$env:PATH = "D:\msys64\ucrt64\bin;" + $env:PATH
cmake -S . -B build_T123 -G Ninja -DCMAKE_BUILD_TYPE=Release -DPIANOSTUDIO_BUILD_TESTS=ON
cmake --build build_T123 --parallel
ctest --test-dir build_T123 --output-on-failure
```

- 可执行文件固定输出到 `<源码根>/dist_qt/`。**多个 agent 在同一目录下并行构建会互相覆盖** —— 所以必须各自在独立 worktree 中工作（见 §3）。
- `build_qt.bat` 是负责人的一键打包脚本，agent 日常验证用上面的命令即可。
- CI 同时跑 MSVC 和 MSYS2 两套编译器：避免 GCC 专有扩展，注意 MSVC 的警告与 `<windows.h>` 宏冲突（`min`/`max`）。

---

## 3. 多 Agent 协作与隔离

1. **一个任务 = 一个分支 = 一个独立工作副本**。分支名：`agent/<任务ID>-<简短描述>`，如 `agent/T012-metronome-accent`。不在 `main` 上直接提交。
2. **开工前**读 [TASKS.md](docs/agents/TASKS.md)，确认：任务 ID、范围、允许修改的文件/目录、依赖的任务。只改声明范围内的文件；需要越界时停下来报告。
3. **TASKS.md 只由负责人（或指定的协调 agent）修改**。普通 agent 不要编辑它，在最终报告中汇报状态即可。
4. **不要修改其他进行中任务声明的文件**。发现必须改，报告冲突，等待负责人决定。
5. **接口先行**：跨模块的改动（如新增 `audio_engine.h` 接口）先在报告里提出接口草案，经确认后再实现。不要为了自己方便修改公共头文件的既有签名。
6. **开工前与提交前都 `git fetch` 并 rebase 到最新 `main`**，自行解决冲突后重新构建与测试。
7. 合并到 `main` 由负责人完成。agent 完成后停在“分支已提交、测试通过”的状态。

---

## 4. 代码规范

### 4.1 实时音频线程铁律（`audio_*`、`synth_engine`、`accompaniment_player` 的回调路径、CLAP `process`）

- 禁止：堆内存分配/释放（`new`、`std::vector::push_back` 扩容、`std::string` 拼接）、互斥锁、Qt 对象/信号、文件 I/O、日志输出、可能阻塞的系统调用。
- 跨线程通信使用既有的无锁环形缓冲/原子量；新增无锁结构必须附带并发单元测试，并在注释中写明内存序选择理由。
- 修改实时路径后，在报告中说明是否影响 [docs/perf_baseline.md](docs/perf_baseline.md) 中的指标。

### 4.2 通用

- 纯逻辑放 `src/` 核心层并配测试；`src/qt/` 只做界面与绑定。
- 新代码风格与相邻文件保持一致；不做与任务无关的重命名、重排或批量格式化。
- 单文件超过约 800 行时，在报告中建议拆分，不要在功能任务中顺手大重构。
- 用户可见文字使用简体中文，并与现有措辞一致。

### 4.3 测试

- 每个新功能/修复都要有对应测试（纯逻辑必测；UI 至少把逻辑抽出来测）。
- 测试文件**按模块命名**（`test_<模块>.cpp`），不要按开发阶段命名（不要再新建 `test_phaseXX_*.cpp`）。
- 新测试文件需加入 `tests/CMakeLists.txt`（高冲突文件，遵守 §1 规则）。

---

## 5. 第三方代码

- 引入新依赖前必须先获得负责人同意，并确认许可证兼容（项目为开源发布；LGPL 只能动态链接，参考现有 SoundTouch 做法）。
- 第三方代码**单独一个提交**：`chore(vendor): add <库名> <版本> (<许可证>)`，不得与业务代码混在同一提交。
- 同步更新 `THIRD_PARTY_LICENSES.md`。不修改 `third_party/` 中的源码；确需打补丁时单独提交并在报告中说明。

---

## 6. 提交规范

- 格式：Conventional Commits，**scope 用模块名**，不用阶段名。
  - ✅ `feat(metronome): add accent on downbeat`
  - ❌ `feat(phase-4a): ...`
- 每个提交只做一件事，自有代码建议 ≤ 400 行改动；更大的改动拆成多个可独立构建的提交。
- 每个提交都必须能通过构建与测试。
- 不提交 `build_*/`、`dist_qt/`、zip、个人配置等（遵守 `.gitignore`）。

---

## 7. 文档同步（完成定义的一部分）

改动影响以下内容时，在同一分支中更新对应文档：

| 改动类型 | 需要更新 |
| :--- | :--- |
| 用户可见功能 | `README.md` 功能列表 |
| 架构/模块/线程模型 | `REQUIREMENTS.md` 相关章节、本文件“模块地图” |
| 视觉 Token | `DESIGN.md` |
| 依赖/构建工具 | `THIRD_PARTY_LICENSES.md`、`ENVIRONMENT.md`（本地文件，未纳入版本库） |
| 性能相关 | `docs/perf_baseline.md` |

发现与代码不一致的过期文档，在报告中列出（不在本任务范围内则不擅自大改）。

---

## 8. 完成标准（Definition of Done）

- [ ] 只改了任务声明范围内的文件
- [ ] 已 rebase 到最新 `main`，构建通过，`ctest` 全部通过
- [ ] 新逻辑有测试；实时线程规则已自查
- [ ] 文档已同步
- [ ] 提交符合 §6
- [ ] 按 [AGENT_CHECKLIST.md](docs/agents/AGENT_CHECKLIST.md) 末尾模板输出最终报告
