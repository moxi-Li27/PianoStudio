# 项目负责人清单（给你自己用）

> 核心思路：**你负责“决定做什么”和“审查合并”，agent 负责“在划定范围内做完并证明它对”。**
> 并行的 agent 越多，你越要把精力放在“拆任务”和“审查”上，而不是写提示词让它们随意发挥。

---

## 一、一次性准备（现在就做）

- [ ] 审阅并提交 `AGENTS.md` 与 `docs/agents/`（建议提交信息：`docs(agents): add multi-agent rules and checklists`）
- [ ] 处理当前遗留问题（可各开一个小任务交给 agent）：
  - [ ] **撤销误改的版本号**：工作区中 `CMakeLists.txt` 有未提交改动把 1.2.0 改回了 1.1.1，执行 `git checkout -- CMakeLists.txt` 恢复为 1.2.0
  - [ ] **过期文档**：`REQUIREMENTS.md`、`ENVIRONMENT.md` 仍写着 ElaWidgetTools（已在 `3fc6bd6` 移除）；README/DESIGN 未提及 CLAP 宿主与伴奏音轨
  - [ ] 将 `tests/test_phase2b_core.cpp` 按模块拆分并重命名
  - [ ] 新建 `CHANGELOG.md`，补记 v1.1.0 → v1.2.0
- [ ] 在 REQUIREMENTS.md 的路线图里写下**接下来 1–2 个版本要做什么、明确不做什么**（这是你拒绝 agent 扩张范围的依据）
- [ ] （可选）GitHub 上给 `main` 开启分支保护：必须 CI 通过才能合并

---

## 二、拆分与分配任务（每批并行开发前）

### 拆分原则
- [ ] **按模块拆，不按功能层拆**：同一时间每个模块最多一个 agent（参照 AGENTS.md 的模块地图）
- [ ] **高冲突文件**（`CMakeLists.txt`、`main_window*`、`audio_engine.h` 等）同一时间只分给一个任务；其他任务要改，就排在它后面
- [ ] 跨模块的需求，先单独开一个“接口任务”定义头文件，合并后再并行实现两边
- [ ] 每个任务控制在**你半小时内审得完**的量（约 ≤ 800 行自有代码）
- [ ] 并行数量建议从 **2 个** 开始，熟练后再加到 3–4 个；超过你的审查速度就没有意义

### 分配步骤
- [ ] 在 [TASKS.md](TASKS.md) 填写任务卡（ID、范围、允许修改的文件、验收标准、依赖）
- [ ] 每个 agent 使用**独立工作副本**：
  - 在 Antigravity 中启动子 agent / swarm 成员时选择 `share` 或 `branch` 工作区模式；或
  - 手动：`git worktree add ..\piano-T012 -b agent/T012-xxx main`，然后在该目录开新对话
- [ ] 用下面的模板给 agent 下任务

### 任务提示词模板

> 前提：新对话的**工作区必须打开该 agent 自己的工作副本**（单 agent 时可直接用 `d:\piano`），这样 `AGENTS.md` 会自动加载。只在聊天里告诉它路径，规则不一定生效。

```text
任务 T0XX：<标题>（任务卡见 docs/agents/TASKS.md）
工作副本：<d:\piano 或 d:\piano-T0XX>，分支：agent/T0XX-<描述>

开始前先读 AGENTS.md 和 docs/agents/AGENT_CHECKLIST.md，严格按清单执行。

需求：<用你自己的话描述想要什么、为什么要（对应哪类用户场景）>
验收标准：
1. <能看到/能验证的结果>
2. <需要的测试>
允许修改：<文件/目录>（不写则由你先提出计划，等我确认）
不要做：<明确排除的内容>

动手前先给我计划（改哪些文件、怎么测、怎么拆提交），我确认后再写代码。
```

> 大任务先用 `/plan` 让 agent 出方案、你批准后再执行；设计没想清楚时用 `/grill-me` 让 agent 反过来问你。

---

## 三、审查与合并（每个任务完成后）

- [ ] 先读 agent 报告中的“需要重点审查的地方”和“触碰的高冲突文件”
- [ ] `git diff main...agent/T012-xxx --stat`：有没有越界文件？有没有版本号、CI、用户数据改动？
- [ ] 重点人工审查：实时音频回调路径、无锁结构、线程间共享状态、公共头文件签名变更、新增依赖的许可证
- [ ] 在自己机器上跑一次：构建 + `ctest` + **实际弹几下琴**（延迟、卡顿、音色）
- [ ] 不满意 → 在同一个对话里给出具体意见让它改，不要另开新 agent 重做
- [ ] 合并顺序：先合基础/接口任务，再合依赖它的任务；每合一个，通知其余进行中的 agent rebase
- [ ] 合并后更新 TASKS.md 状态；删除 worktree：`git worktree remove ..\piano-T012`
- [ ] 如果你纠正了 agent 的同一类错误两次以上 → 补进 AGENTS.md（或用 `/learn`）

---

## 四、阶段收尾（每完成一批任务 / 每个版本前）

- [ ] 开一个**只读审查任务**：“不要修改任何文件，对照 AGENTS.md 和 REQUIREMENTS.md 审查 main 分支：线程安全、文档与代码不一致、测试缺口、范围外功能”
- [ ] 根据审查结果开修复任务，修完再进入发布
- [ ] 对照 `docs/perf_baseline.md` 重新测一次延迟/CPU，确认没有退化

---

## 五、发布流程（只由你执行，不交给 agent 即兴发挥）

1. [ ] `main` 干净，CI 全绿
2. [ ] 确定版本号（SemVer：新功能 → minor，只修 bug → patch）。**同一个版本号只能用一次**
3. [ ] 更新 `CHANGELOG.md` 与 `CMakeLists.txt` 中的 `VERSION`，提交：`chore(release): vX.Y.Z`
4. [ ] `git tag vX.Y.Z` → `git push origin main --tags`（CI 自动构建并发布 Release）
5. [ ] 下载 CI 产出的 zip 在干净环境中试运行一次
6. [ ] 本地旧的 `PianoStudio-*.zip` 可删除，以 GitHub Release 为准

> 熟练后可以把这几步写成脚本或一个 skill，让 agent 按固定步骤执行，但版本号仍由你指定。

---

## 六、日常习惯

- [ ] 每天开始前看一眼 TASKS.md，确认没有“进行中”但已无人负责的任务
- [ ] 一个对话只做一个任务；对话变长就用 `/compact`，或者结束后开新对话
- [ ] 长时间无人值守的任务用 `/goal`，并写明完成条件（如“CI 全绿 + 测试通过 + 文档已同步”）
- [ ] 想加新功能时先问自己：它在 REQUIREMENTS 的路线图里吗？不在 → 先写进路线图，或者放弃
