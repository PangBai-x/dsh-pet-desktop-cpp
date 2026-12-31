# PR 报告 · 整体排查善后：Hermes 桥默认路径随硬改名对齐 + C++ CI 产物通配符修正（4.5.17，不 bump）

- 日期：2026-12-31（用户口径「整体检查项目，看有没有不对照和残留」；本报告只覆盖**改变运行行为**的两处修正，同批纯文档口径校准记台账 R90 追加，按纪律豁免第 2/3 条）
- 版本：`4.5.17`（**不 bump**：产品 C++ 代码零改动；改动面 = `integrations/hermes-pet-bridge` 默认路径 + CI 工作流配置）
- 基线：`6b5fd868`；台账：本仓 `docs/fork-deltas-archive.md` R90 追加
- 范围：实现 1 文件 / CI 配置 1 文件 / 配套元数据与说明 2 文件（`git diff --numstat` 见下），合计 +29 / −15 行

## 一、核心行为

| # | 能力 | 说明 |
|---|---|---|
| 1 | Hermes 桥接插件默认事件文件跟随桌宠数据目录 | `_events_path()` 未设 `DSH_PET_HERMES_EVENTS` 时，Windows 写 `%APPDATA%\dsh-pet-desktop-cpp\agent-events\hermes.jsonl`，其它平台按 C++ `core/Paths` 的 `QStandardPaths::AppDataLocation` 口径（org `PangBai-x` / app `dsh-pet-desktop-cpp`，尊重 `XDG_DATA_HOME`）。此前默认仍是旧 Python 版目录 `dsh-pet-standalone-webm-chat`——4.5.1 硬改名后 C++ 桌宠不再读写该目录 |
| 2 | C++ CI 工作流产物通配符跟随产品名 | `cpp-build-platforms.yml` 的 artifact 名与 4 条上传路径由 `whale-pet-cpp-*` 改为 `dsh-pet-desktop-cpp-*`，与 `cpp/scripts/package_posix.py` 的实际产物名一致；此前因 `if-no-files-found: error` 手动触发必在「Upload artifacts」失败 |

## 二、修改文件说明

### 实现（运行行为）

| 文件 | +/− | 改了什么 + 为什么 |
|---|---|---|
| `integrations/hermes-pet-bridge/__init__.py` | +11 / −2 | `_events_path()`：Windows 分支目录名改 `dsh-pet-desktop-cpp`；POSIX 分支由 `~/.config/dsh-pet-standalone-webm-chat` 改为 `~/Library/Application Support/PangBai-x/dsh-pet-desktop-cpp`（macOS）或 `$XDG_DATA_HOME`（缺省 `~/.local/share`）`/PangBai-x/dsh-pet-desktop-cpp`；新增 `import sys` 与 5 行口径注释。`DSH_PET_HERMES_EVENTS` 覆盖分支不变 |
| `.github/workflows/cpp-build-platforms.yml` | +7 / −7 | artifact `name` 与 `path` 4 条通配符改新名；头注释更正为「仅手动触发、本仓目前没有按 tag 自动构建的工作流」（旧版 Python 的三条 `build-*.yml` 已随 R87 删除） |

### 配套元数据 / 说明

| 文件 | +/− | 说明 |
|---|---|---|
| `integrations/hermes-pet-bridge/plugin.yaml` | +1 / −1 | 插件自身版本 1.2.1 → 1.2.2（默认路径变更） |
| `integrations/hermes-pet-bridge/README.md` | +10 / −5 | 安装步骤 3 的配置文件名改 `cpp-config.json`（位于 `%APPDATA%\dsh-pet-desktop-cpp\`）、示例路径与三平台默认路径说明同步 |

### 未改动

- `integrations/dsh-pet-bridge/*`（DSH 桥接）：桥目录 `%APPDATA%\dsh-pet-bridge` 与 C++ `AgentLink::bridgeDirFor` 一致，无需改；其 `package.json` 的 `"license": "MIT"` 属实（与上游 v4.4.0 逐字节一致，是上游 MIT 原文件），不是口径错误。
- 两个 `integrations/` 子目录在本次之前与上游 v4.4.0 逐字节一致（`git diff v4.4.0 HEAD -- integrations/` 为空）；本次仅 Hermes 桥两文件产生 fork 修改。

## 三、实现要点

- 默认路径只做「目录名替换 + POSIX 基目录对齐 Qt」，不改记录格式、节流、聚合与异常吞没逻辑；显式 `DSH_PET_HERMES_EVENTS` 优先级不变，已按旧 README 显式配置 `custom_agents[].path` 的安装不受影响（两端仍指向同一文件）。
- C++ 侧 `agent_link.custom_agents[].path` 只做非空与 500 字符清洗（`AgentLink.cpp`），不限制目录，所以旧路径与新路径都能被读取——本次是把「默认落在旧产品目录」的不对照消掉，不是修复读取失败。
- CI 工作流只动上传步骤的匹配串；构建、依赖、打包命令与触发条件未改。

## 四、性能分析

- `_events_path()`：本机 Windows 实测 **7.61 µs/call**（n=20,000，单循环样本，Python 3.11）。改动只多一次 `sys.platform` 比较（且仅在非 Windows 分支），环境变量读取与 `Path` 构造数量不变。
- 无新增系统调用 / 网络 / 磁盘 / 线程：目录创建仍只在首次 `_append_event` 写盘时发生（`mkdir(parents=True, exist_ok=True)`，与改前相同）。
- 内存无增长：模块级状态（锁、会话表、实例 ID）未动。
- CI 通配符为纯字符串匹配，无运行期成本。

## 五、实机运行记录

本机 Windows（Python 3.11，`.venv`），以 `importlib` 直接加载插件文件、临时目录充当各环境变量：

```text
win  APPDATA set      -> <tmp>\Roaming\dsh-pet-desktop-cpp\agent-events\hermes.jsonl
posix XDG_DATA_HOME  -> <tmp>\xdg\PangBai-x\dsh-pet-desktop-cpp\agent-events\hermes.jsonl
posix default        -> ~\.local\share\PangBai-x\dsh-pet-desktop-cpp\agent-events\hermes.jsonl
override env         -> override.jsonl
append_event wrote   -> 118 bytes; {"ts":...,"agent":"hermes","inst":"...","state":"working","tool":"bash"
```

末行是走插件自身 `_append_event("working", "bash")` 的端到端写入：文件落在新默认路径下（首次写自动建目录）。

CI 工作流无法在本机触发（需 GitHub runner），做的是静态对账：PyYAML 解析通过；用 `package_posix.py` 的 4 个产物名模板（`-linux-<arch>.tar.gz` / `-x86_64.AppImage` / `-macos-<arch>.dmg` / `.zip`）逐一对 `fnmatch` 校验 4 条通配符，全部命中。

## 六、测试与验证

- `python cpp/scripts/verify_all.py`：改动前（HEAD 基线）build 8.7s / tests 25.4s / self-test 1.0s；改动后 `--skip-build` 复跑 **12 套 / 27 任务 / 317 passed / 4 skipped，自检 112 PASS**（产品 C++ 未改，结果不变）。
- `python -m ruff check --config python/pyproject.toml .`：全净（含改后的 `__init__.py`）。
- `python scripts/ledger_index.py --check`：一致（本次追加后 90 轮 / 427 段）。
- 两仓当前文档相对链接 0 失效；跟踪文件敏感值扫描 0 命中。

## 七、已知限制与后续

- **仍含旧名的内部标识（未改，待用户裁定）**：CMake 工程 / 目标名 `whale_pet_cpp`（产物名已是 `dsh-pet-desktop-cpp`）、Windows 热键窗口类名 `WhalePetCppHotkeyWindow`、macOS 包标识 `cn.whalepet.cpp`、Linux `.desktop` 的 `Comment=Whale Pet C++ (Qt 6)`。均不影响产物名与行为；改 CMake 目标名会让 `cpp/build/*.sln` 换名（已打开的 VS 解决方案需重开），包标识属于命名决策。
- Hermes 桥在 macOS / Linux 的默认路径只按 Qt 口径推导，未在目标机实跑（属 C17 真机验收范围）。
- `THIRD_PARTY_NOTICES.md` 第 3/5/6/8 节仍按旧 Python 打包口径描述（lunar-python、节日语录来源、`requirements.txt`、Android 客户端）；对 C++ 包属多列不漏列，法律上安全，未在本次改写。

## 八、风险与回滚

- 风险低：默认路径只在「未显式设置 `DSH_PET_HERMES_EVENTS`」时生效；已按旧说明把 `custom_agents[].path` 指到旧目录的安装，若同时重装了本插件且未设环境变量，事件会写到新目录而旧路径不再更新——把 `custom_agents[].path` 改成新路径（或设环境变量指回旧文件）即可。
- 回滚：`git revert` 本提交即可，无落盘状态；已写到新目录的 `hermes.jsonl` 不影响运行。
