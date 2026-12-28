# PR 报告 · R74–R76 合并交付证据：移除旧 Python 兼容 / C++ 全量验证提速 / 自检提速（4.5.2–4.5.4）

- 日期：2026-12-29（**回顾补录**：三笔改动当日已提交并逐笔记入 R74–R76 台账；本报告按 `AGENTS.md`「Delivery evidence discipline」合并补写，事实来源为归档卷 R74 / R75 / R76、`git diff --numstat` 与当日 `verify_all.py` 实测）
- 版本：`4.5.1` → `4.5.4`
- 提交：`f22924cb`（4.5.2 / R74）/ `e3198ce1`（4.5.3 / R75）/ `f9f2b68d`（4.5.4 / R76），基线 `bbf72a79`
- 台账：本仓 `docs/fork-deltas-archive.md` R74 / R75 / R76
- 范围：实现 40 文件次、测试 4 文件次、文档 12 文件次（三笔合计 56 文件次；+526 / −1125 行）

## 一、核心行为

R74–R76 是 C++ 主线（`cpp/`，Qt 6.12.1 LTS）独立完成后的三次收敛：**「C++ 作为全新独立桌宠，不与旧 Python 版冲突、不用考虑兼容旧版升级；把约 7 分钟的全量验证压到 4 分钟内；增量全量也跑一遍并给主程序自检加慢点计时、看能否提速」**。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 移除全部旧 Python 版兼容逻辑（4.5.2） | 删旧配置导入、旧角色根扫描、旧角色 id `shenshen → dafeiyu` 磁盘迁移、旧变体自启与卸载清理清单；保留 `legacy::importConfig` / `knownKeys` 等纯 JSON 归一化工具供 `cpp-config.json` 与设置页导入导出共用；剩余标识统一为 `dsh-pet-desktop-cpp` |
| 2 | 全量验证提速（4.5.3） | MSVC `/MP` + `pet_cpp_core` 预编译头 + `cmake --build --parallel`；新增 `cpp/scripts/verify_all.py`（主套 183 函数按 `-functions` 轮转拆 16 组并行 + 其余 11 套同时跑）；`test_core` 钥匙串条目按 pid 隔离避免并行互删；自检慢点诊断 `PET_SELFTEST_TIMING=1` |
| 3 | 自检提速与慢点计时默认输出（4.5.4） | `runSelfTest` 只构造唯一 `PetWindow` 并复用主窗素材索引（去掉独立 `CharacterLibrary::load()` 与 `captureWindow` / `schedulerWindow` 两次重复窗口构造）；相邻检查 ≥100ms 默认输出 `[self-test] SLOW` 与总耗时，`PET_SELFTEST_TIMING=0` 关闭 |

**红线 / 不变量**：C++ 与旧 Python 版完全独立、数据目录 `%APPDATA%/dsh-pet-desktop-cpp` 硬改名不兼容旧版；自检项与 112 条 `PASS` 数量不变；全量验证提速只改并行/构建/诊断策略，不弱化断言；三笔均未打包、未发 Release。

## 二、修改文件说明

### 4.5.2（`f22924cb`）— 移除旧 Python 兼容（37 文件，+105 / −1086）

#### 实现

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/core/CharacterMigration.cpp` / `.h` | +0 / −114、+0 / −13 | 删旧角色 id `shenshen → dafeiyu` 磁盘迁移实现 |
| `cpp/src/core/CharacterRoots.cpp` / `.h` | +0 / −41、+1 / −12 | 删 `legacy::legacyRoots()`；`characterDirNames` 去掉 `shenshen` 兜底 |
| `cpp/src/core/LegacyConfigImport.cpp` / `.h` | +0 / −50、+2 / −20 | 只保留纯 JSON 归一化工具，去掉 `roamingBaseDir()` / `candidatePaths()` |
| `cpp/src/core/Config.cpp` / `.h` | +0 / −43、+0 / −8 | 删 `ConfigStore::importLegacyFrom()` |
| `cpp/src/app/AppController.cpp` / `.h` | +6 / −43、+0 / −1 | 删首次启动导入分支、旧角色迁移调用与 `legacyRoots` 实参 |
| `cpp/src/main.cpp` | +1 / −78 | 删 M4-T8 / M4-T93 自检段与旧参数 |
| `cpp/src/platform/win/AutoStart.cpp` / `AutoStart.h` | +2 / −13、+1 / −2 | `kKnownValueNames` / `AutoStartSpec` 只保留本产品标识 |
| `cpp/src/core/UninstallCleanup.cpp` | +1 / −3 | `siblingDirPatterns` 只保留 `dsh-pet-desktop-cpp*` |
| `cpp/src/core/CharacterLibrary.cpp` / `.h` | +16 / −40、+11 / −20 | 去掉 `legacyRoots` 参数，搜索顺序简化为用户目录 → 内置素材库 |
| `cpp/src/ui/PetWindow.cpp` / `.h` | +7 / −11、+1 / −3 | 同步 `legacyRoots` 参数移除 |
| `cpp/src/ui/SettingsDialog.cpp` / `.h` | +3 / −5、+0 / −3 | 同步 `legacyRoots` 参数移除 |
| `cpp/src/core/NetworkInfo.cpp` / `OcrService.cpp` / `Paths.h` / `Updater.cpp` | +1 / −1 各 | UA / Ort 环境名 / 注释 / 更新器临时目录名统一 `dsh-pet-desktop-cpp` |
| `cpp/src/platform/win/ForegroundWindow.cpp` / `SecretStore.cpp` | +1 / −2、+1 / −1 | 全屏探测进程排除与凭据注释统一 |
| `cpp/CMakeLists.txt` / `cpp/packaging/dsh-pet-desktop-cpp.iss` / `packaging/dsh-pet.iss` / `pet/__init__.py` | +1 / −3、+1 / −1 ×3 | 版本 `4.5.1` → `4.5.2` 与构建配置同步 |

#### 测试

| 文件 | 增删 | 覆盖 |
|---|---|---|
| `cpp/tests/test_core.cpp` | +4 / −341 | 删旧版配置导入 / 旧角色根发现 / 旧角色迁移三族测试，`configParseAndNormalize` 保留纯 JSON 解析覆盖 |
| `cpp/tests/test_uninstall.cpp` | +2 / −2 | 兄弟目录改为 `dsh-pet-desktop-cpp-2` |

#### 文档

| 文件 | 增删 | 说明 |
|---|---|---|
| `AGENTS.md` | +7 / −197 | 快照与阅读纪律同步 R74 |
| `cpp/README.md` | +4 / −3 | 现状、路线表、M4-T8 / M4-T93 行标注移除 |
| `docs/fork-deltas-archive.md` / `docs/fork-deltas.md` | +23 / −1、+3 / −2 | R74 台账与目录 |

### 4.5.3（`e3198ce1`）— 全量验证提速（10 文件，+382 / −16）

#### 实现

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/scripts/verify_all.py`（新） | +308 / −0 | 仅标准库：读 `-functions` 拆分主套 183 函数为 16 组并行、其余 11 套同时跑；解析 `-o <file>,txt` 的 `Totals:` 并扣除重复 init/cleanupTestCase；从 CMakeCache 取 `CMAKE_COMMAND` / `Qt6_DIR`、注入 Qt bin 与 `QT_QPA_PLATFORM=offscreen`；分阶段计时、失败打印 `FAIL!` 并非零退出；支持 `--clean` / `--skip-build` / `--skip-selftest` / `--jobs N` / `--cmake` |
| `cpp/CMakeLists.txt` | +22 / −1 | MSVC `add_compile_options(/MP)` + `pet_cpp_core` `target_precompile_headers`（只放 Qt/STL 第三方头） |
| `cpp/src/main.cpp` | +8 / −1 | `runSelfTest` 增加 `PET_SELFTEST_TIMING=1` 打印 ≥100ms 慢点（默认静默） |
| `packaging/dsh-pet.iss` / `pet/__init__.py` | +1 / −1 各 | 版本 `4.5.2` → `4.5.3` |

#### 测试

| 文件 | 增删 | 覆盖 |
|---|---|---|
| `cpp/tests/test_core.cpp` | +7 / −3 | `initTestCase()` / `cleanupTestCase()` 钥匙串条目改 `cpp-tests-<pid>`，断言改前缀匹配，避免分组并行互删凭据 |

#### 文档

| 文件 | 增删 | 说明 |
|---|---|---|
| `cpp/README.md` | +13 / −1 | 「构建与测试」加一键脚本用法与加速说明、现状行与路线表加 M4-T145 |
| `AGENTS.md` | +6 / −6 | 快照同步 R75 |
| `docs/fork-deltas-archive.md` / `docs/fork-deltas.md` | +14 / −1、+2 / −1 | R75 台账与目录 |

### 4.5.4（`f9f2b68d`）— 自检提速与慢点计时默认输出（9 文件，+39 / −23）

#### 实现

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/main.cpp` | +12 / −9 | `runSelfTest` 提前构造唯一 `PetWindow window`，`const CharacterLibrary &library = window.library()` 复用主窗素材索引；`captureWindow` / `schedulerWindow` 改为 `window` 引用别名；慢点计时默认开启（≥100ms 输出 `[self-test] SLOW`，结尾 `[self-test] 耗时 <N> ms`），`PET_SELFTEST_TIMING=0` 可关 |
| `cpp/CMakeLists.txt` / `packaging/dsh-pet.iss` / `pet/__init__.py` | +1 / −1 各 | 版本 `4.5.3` → `4.5.4` |

#### 测试

| 文件 | 增删 | 覆盖 |
|---|---|---|
| `cpp/tests/test_core.cpp` | +1 / −1 | 版本断言同步 `4.5.4` |

#### 文档

| 文件 | 增删 | 说明 |
|---|---|---|
| `cpp/README.md` | +3 / −2 | 加速段与现状行/路线表更新 M4-T146 |
| `AGENTS.md` | +6 / −6 | 快照同步 R76 |
| `docs/fork-deltas-archive.md` / `docs/fork-deltas.md` | +12 / −1、+2 / −1 | R76 台账与目录 |

### 未改动（有意）

- `pet/` 下除 `__init__.py` 版本号外的 Python 源码与 `tests/` Python 套件：C++ 为全新独立产品，Python 版仅保留只读资产；Python 基线 7515 passed / 15 skipped（收集 7530）未受影响。
- 打包发布脚本与 GitHub 工作流：三笔均未打包、未发 Release、未推标签。

## 三、实现要点

- **并行测试隔离**：`test_core` 的钥匙串用例原先使用固定键 `test/dsh/token/cpp-tests`，16 组并行时各进程 `initTestCase` / `cleanupTestCase` 互删对方条目；改为按 `QCoreApplication::applicationPid()` 后缀隔离后并行稳定。
- **汇总口径**：`verify_all.py` 按 `-o <file>,txt` 解析每组 `Totals:`，扣除每组重复计入的 `initTestCase` / `cleanupTestCase`，与整跑对照为 **313 passed / 4 skipped**。
- **自检复用**：`--self-test` 原先独立构造 `CharacterLibrary::load()`、`captureWindow`、`schedulerWindow` 与 `PetWindow`，重复建素材索引；改为单一 `PetWindow` 的库引用与窗口别名后检查项与 112 条 `PASS` 不变，慢点只剩角色素材索引 437–451ms、设置对话框构造 145–150ms、本地 OCR 模型加载 188–190ms。

## 四、性能分析

**方法（可复现）**：本机 Windows + MSVC + Qt 6.12.1 LTS，`python cpp/scripts/verify_all.py [--clean|--skip-build]` 与 `./cpp/build/Release/dsh-pet-desktop-cpp.exe --self-test`；数字来自 R75 / R76 台账当日实测（三笔提交当时未单独采集逐路径基准，本节为归档实测回顾，非补造）。

| 指标 | 实测 | 归属（热路径 / 新增 / 既有） |
|---|---|---|
| clean 全量构建 | 218s → 125s（仅 `/MP`）→ **78s**（再 + PCH + `--parallel`） | 既有构建路径优化 |
| 12 套 QtTest 阶段 | 95s → **15s**（主套 76–87s 拆 16 组 + 其余 11 套并行） | 新增并行调度 `verify_all.py` |
| clean 全量验证 | 约 7 分钟 → **94.9s**（build 77.5s / tests 15.0s / self-test 2.4s） | 端到端验证 |
| 增量全量验证（4.5.3） | **17.4s / 17.3s**（`--skip-build` 连跑两次） | 新增脚本 |
| 增量全量验证（4.5.4，改 2 个源文件） | **31.4s**（build 15.5s / tests 14.8s / self-test 1.0s）；无构建负载 **17.5s** | 新增脚本 |
| 主程序自检耗时 | 2.4s → **0.92–0.94s**（两次 939 ms / 923 ms），112 PASS 不变 | 既有自检热路径 |
| 自检慢点 | 角色素材索引 437–451ms、设置对话框 145–150ms、本地 OCR 模型 188–190ms | 既有窗口/素材构造 |

稳态开销与新增系统调用：`verify_all.py` 仅标准库、无常驻进程，测试期额外启动 16 + 11 个子进程；`PET_SELFTEST_TIMING` 仅在 `--self-test` 生效，只增加相邻 `check` 的时间差计算与 ≥100ms 时的一行输出；内存增长未单独采集（C++ 启动期窗口复用反而减少一次 `CharacterLibrary::load()`）。

## 五、实机运行记录

| 项目 | 实测结果 | 来源 |
|---|---|---|
| 4.5.2 全量 Release 构建 + 12 套 QtTest + `--self-test` | 12 套 **100% passed**；`--self-test` **112 PASS**（原 124，减去 12 条旧版兼容项） | R74 台账 |
| 4.5.3 `verify_all.py --clean` | **94.9s** 全绿（313 passed / 4 skipped / 112 PASS） | R75 台账 |
| 4.5.4 增量全量验证（改 `main.cpp` + touch `Config.cpp`） | **31.4s** 全绿（27 任务 / 313 passed / 4 skipped / 112 PASS） | R76 台账 |
| 4.5.4 `verify_all.py --clean` | 全量验证通过 | R76 台账 |
| 台账与静态检查 | `python scripts/ledger_index.py --check` 一致（76 轮 / 408 段，补录后 409 段）；`ruff check .` 全净（补录前曾检出 `verify_all.py:291` F541，已修） | 2026-12-29 排查 |
| 报告纪律守门 | `tests/test_pr_report_discipline.py` + `tests/test_ci_workflows.py` **413 passed** | 2026-12-29 排查 |

**无法自动验证 / 有意不做**：
- 真实硬件桌面验收（第四轮差距 C17）仍待打包后进行；三笔按用户口径均未打包、未发 Release、未推标签。
- 逐路径 CPU / 内存微基准未单独采集，性能节仅列台账已有的端到端与分阶段实测。

---

关联：[归档卷 R74–R76](fork-deltas-archive.md) · [交付证据纪律](../AGENTS.md) · [台账目录](fork-deltas.md)
