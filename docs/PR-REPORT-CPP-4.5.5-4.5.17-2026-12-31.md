# PR 报告 · R77–R90 合并交付证据：未装 DSH 守卫 / 配图按角色隔离 / 仓库结构收口 / 气泡跟随（4.5.5–4.5.17）

- 日期：2026-12-31（**回顾补录**：14 笔改动已逐笔提交并记入 R77–R90 台账；本报告按 `AGENTS.md`「Delivery evidence discipline」合并补写，事实来源为归档卷 R77–R90、`git diff --numstat` 与 2026-12-31 本机 `cpp/scripts/verify_all.py` 实测）
- 版本：`4.5.4` → `4.5.17`（R78 复打 4.5.5 不 bump 版本）
- 提交：`a28dffef`（R77）/ `cc97865f`（R78）/ `d32ea366`（R79）/ `b8d3f4f9`（R80）/ `54d7d164`（R81）/ `7d95aca5`（R82）/ `c3ece2ec`（R83）/ `2179d7a5`（R84）/ `cc39d816`（R85）/ `77dda956`（R86）/ `73f9d05f`（R87）/ `c6c999c9`（R88）/ `d579a8dc`（R89）/ `758a161b`（R90），基线 `96c0f47a`
- 台账：本仓 `docs/fork-deltas-archive.md` R77–R90
- 范围：实现 480 文件次、测试 402 文件次、文档 76 文件次（14 笔合计 **958 文件次；+6,282 / −310,706 行**，其中 R87 迁移旧 Python 占 733 文件次 / −308,004 行）

## 一、核心行为

R77–R90 围绕用户 2026-12-29～12-30 的连续反馈收敛 C++ 主线：**「没装 DSH 就直接提示不装」「包里别有多余产物」「配图/彩蛋/托盘按角色包隔离、菜单收紧」「修 xiaoke 提起头顶缺失」「配置保存别再弹拒绝访问」「旧版 Python 移出 git、以后只提交 C++」「自言自语气泡收敛并跟随桌宠拖拽」**。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 未安装 DSH 直接提示不装（4.5.5 / R77） | 不再自动建空壳 `~/.dsh/profiles/web` 并装 `@dsh-pet/bridge`；`DshBridge` 区分真实 DSH 与占位空壳，缺失时显式提示且不执行安装 |
| 2 | 打包去冗余与防呆（4.5.5 复打 / R78） | `[Files]` 加 `Excludes` 排除 `*.tmp/*.part/*.log/*.pdb/*.converting.lock` 与 `frameseq`；仅 SQLite 驱动、桥接仅 3 个运行文件；清理约 4.1 GB 被忽略的旧产物 |
| 3 | 彩蛋/配图/头像按角色包隔离、托盘随角色、菜单收紧（4.5.6–4.5.8 / R79–R81） | 「厉害了我的鲸」→「厉害了我的宝」；配图池 `big_blue_fat_fish → dafeiyu` 与 `xiaoke` / `other` / `General` 分类，不跨包回落；托盘图标随角色切换、菜单默认圆角 12→10 / 图标 16px；xiaoke 透明托盘图标 |
| 4 | 对话窗 UI 收口（4.5.9 / R82） | 去左上角圆形姓氏徽标、附件改加号、删麦克风左侧无效「停止」、回复朗读改旧版喇叭图标 |
| 5 | xiaoke 提起头顶缺失三轮定位与回退（4.5.9–4.5.13 / R82–R84、R86） | 先加贴边上沿安全余量，再定位到源素材被裁；临时平切完整漂浮动作后按用户裁定 `77dda956` 改回原动作 |
| 6 | 配置保存「拒绝访问」有界重试 → 根治（4.5.12 / 4.5.15 / R85、R88） | 先做有界重试；再由日志时序定位根因为设置独立进程外部变更回写竞态，改为外部变更不再回写 |
| 7 | 仓库结构收口（4.5.14 / R87） | 旧 Python 代码移入本地 gitignored `python/`，从 git 删除 733 个文件，仓只提交 C++ 主线，共享 `assets/` / `packaging/` / `docs/` / `integrations/` 留根 |
| 8 | 自言自语气泡方案收敛与拖拽跟随（4.5.16–4.5.17 / R89、R90） | 只留暖黄/柔蓝 + 跟随角色主题（dafeiyu 柔蓝 / xiaoke 暖黄）；拖拽/移动时按 30Hz 重算气泡锚点跟随桌宠（对齐旧版 `SpriteBubbleFollower`） |

**红线 / 不变量**：安装包不含半成品与临时文件；旧 Python 数据目录不做兼容、C++ 硬改名 `%APPDATA%/dsh-pet-desktop-cpp`；仅 C++ 主线入 git；全量验证 12 套 QtTest 不弱化断言；除 R78 复打 4.5.5 本地包外，其余均未打包、未发 Release、未推标签。

## 二、修改文件说明

### 逐笔范围（`git diff --numstat`）

| 提交 | 版本 / 主题 | 文件数 | 实现 / 测试 / 文档 | 增删 |
|---|---|---|---|---|
| `a28dffef` | 4.5.5 · 未装 DSH 守卫（R77） | 11 | 5 / 1 / 5 | +175 / −28 |
| `cc97865f` | 4.5.5 复打 · 打包去冗余（R78） | 4 | 2 / 0 / 2 | +35 / −11 |
| `d32ea366` | 4.5.6 · 彩蛋改名 / 角色隔离 / 菜单收紧（R79） | 23 | 17 / 1 / 5 | +368 / −102 |
| `b8d3f4f9` | 4.5.7 · 配图池分类 / 旧配置迁移 / xiaoke 图标（R80） | 26 | 17 / 1 / 8 | +417 / −174 |
| `54d7d164` | 4.5.8 · 池名 dafeiyu / 透明托盘图标（R81） | 46 | 38 / 1 / 7 | +99 / −96 |
| `7d95aca5` | 4.5.9 · 对话窗 UI 收口（R82，含在途 D97 对齐） | 42 | 34 / 2 / 6 | +4,684 / −2,001 |
| `c3ece2ec` | 4.5.10 · 贴边上沿安全余量（R83） | 9 | 3 / 1 / 5 | +69 / −30 |
| `2179d7a5` | 4.5.11 · xiaoke 漂浮动作平切（R84） | 12 | 6 / 1 / 5 | +63 / −62 |
| `cc39d816` | 4.5.12 · 配置保存有界重试（R85） | 9 | 3 / 1 / 5 | +46 / −23 |
| `77dda956` | 4.5.13 · 改回 xiaoke 原拖拽动作（R86） | 10 | 4 / 1 / 5 | +30 / −43 |
| `73f9d05f` | 4.5.14 · 旧 Python 移出 git（R87） | 733 | 336 / 389 / 8 | +38 / −308,004 |
| `c6c999c9` | 4.5.15 · 外部配置变更不回写（R88） | 10 | 4 / 1 / 5 | +62 / −35 |
| `d579a8dc` | 4.5.16 · 自言自语气泡方案收敛（R89） | 14 | 8 / 1 / 5 | +131 / −76 |
| `758a161b` | 4.5.17 · 气泡跟随拖拽（R90） | 9 | 3 / 1 / 5 | +65 / −21 |
| **合计** | | **958** | **480 / 402 / 76** | **+6,282 / −310,706** |

### 实现要点（关键文件）

| 文件 | 涉及提交 | 改动意图 |
|---|---|---|
| `cpp/src/core/DshBridge.cpp` / `.h` | `a28dffef` | +44/−1、+13/−2：真实 DSH 检测，缺失时不建空壳 / 不装桥接，显式提示 |
| `cpp/packaging/dsh-pet-desktop-cpp.iss` / `cpp/scripts/package_windows.py` | `cc97865f`、`b8d3f4f9`、`54d7d164`、`7d95aca5` | `Excludes` 防呆、仅 `qsqlite.dll`、桥接仅 3 个运行文件、图标与资源路径同步 |
| `cpp/src/core/FunEntry.cpp` / `.h` | `d32ea366`、`b8d3f4f9`、`54d7d164` | 彩蛋改名、按角色包隔离配图池（`dafeiyu` / `xiaoke` / `other` / `General`）、旧标题/目录/alias 迁移、不跨包回落 |
| `cpp/src/ui/PetWindow.cpp` / `.h` | `d32ea366`、`b8d3f4f9`、`54d7d164`、`7d95aca5`、`c3ece2ec`、`2179d7a5`、`d579a8dc`、`758a161b` | 托盘图标随角色、配图窗口、贴边上沿余量、拖拽动作平切与回退、拖拽/移动时气泡锚点刷新 |
| `cpp/src/ui/ChatWindow.cpp` / `.h` | `7d95aca5` | +470/−304、+12/−10：对话窗 UI 收口（去圆形徽标、加号附件、删无效停止、喇叭朗读按钮） |
| `cpp/src/ui/SettingsDialog.cpp` / `UiTheme.cpp` | `7d95aca5`、`d579a8dc` | +1811/−862、+1075/−201：设置页对话框/D97 对齐、菜单尺寸与自言自语气泡方案收敛 |
| `cpp/src/core/Config.cpp` / `AppController.cpp` | `cc39d816`、`c6c999c9`、`7d95aca5` | 配置保存有界重试 → 外部变更不回写根治；设置独立进程写盘竞态收口 |
| `cpp/src/core/BubbleStyle.cpp` / `.h` | `d579a8dc` | 只保留暖黄/柔蓝 + 跟随角色主题（dafeiyu 柔蓝 / xiaoke 暖黄） |
| `assets/dafeiyu/*`、`assets/xiaoke/*` | `b8d3f4f9`、`54d7d164` | `big_blue_fat_fish` → `dafeiyu` 目录改名、xiaoke 透明 `icon.ico` 与 Q 弹澄清图 |
| `packaging/dsh-pet.iss`、`cpp/CMakeLists.txt`、`pet/__init__.py` | 各版本笔 | 版本号四处同步（4.5.5–4.5.17）、安装包条目 |
| `73f9d05f` 删除的 733 个文件 | `73f9d05f` | 旧 Python 实现与测试移入本地 `python/`（gitignored）：`tests/` 388、`pet/` 212、`android/` 69、`scripts/` 40、`tools/` 6、`.github/` 5、根级 7、`cpp/` 3、`docs/` 2、`packaging/` 1；逐文件清单见 `git show --stat 73f9d05f` |

### 测试覆盖

`cpp/tests/test_core.cpp` 在 R77–R90 每笔均有新增或更新用例，含 `dshMissingGuard`、`characterScopedFunAssetsAndTrayIcon`、`characterPoolFoldersAndTrayIcon`、`xiaokeDragClampKeepsVisibleHeadOnScreen`、气泡跟随锚点与配置外部变更断言；`cpp/tests/test_m3b.cpp` 随 `7d95aca5` 同步。

### 未改动（有意）

- `assets/characters/*` 角色包内容、`packs-index.json` 之外的内容分发：不随本次 UI / 配置修复变更。
- `assets/other`、`assets/General` 仍只有说明文件（无图片），按设计放入图片即生效。
- 旧 Python 迁移到 `python/` 后仅作本地参考，不作为仓库 CI 验证项；`ruff.toml` / `pyproject.toml` 规则配置随之位于 `python/pyproject.toml`。

## 三、实现要点

- **DSH 缺失守卫**：通过检测真实 `pnpm-lock.yaml` / 宿主标记区分真实 DSH profile 与历史空壳，缺失时 0 次 runner 调用、不建 `profiles` 目录。
- **包体防呆**：ISCC `[Files]` 用 `Excludes` 兜底，即使 deploy 残留 `.tmp`/`.part`/`.converting.lock` 或首跑供给的 `frameseq` 世代也不会打进安装包。
- **配置写盘竞态**：R85 有界重试只缓解；R88 由 `pet-cpp-9424.log` 时序（`21:15:10.858 朝向已保存` → `21:15:11.177 检测到外部配置变更` → `21:15:11.182 保存失败`）定位为设置独立进程与外部变更同时写盘，改为外部变更只重载不回写。
- **气泡跟随**：按旧版 `SpriteBubbleFollower` 的 30Hz 节流锚点重算 + 拖拽起止关键帧钩子在 C++ 侧复刻，复用主窗位置刷新路径而非新增轮询线程。

## 四、性能分析

**方法（可复现）**：本机 Windows + MSVC + Qt 6.12.1 LTS，`CODEBUDDY_SAFE_DELETE_ENABLED=0 python cpp/scripts/verify_all.py --skip-build`；包体数字来自 R78 复打包实测；其余分阶段数字来自 R75 基线与 R77–R90 台账。

| 指标 | 实测 | 归属（热路径 / 新增 / 既有） |
|---|---|---|
| `verify_all.py --skip-build`（2026-12-31 复测） | **17.3s**（tests 16.0s / 27 任务，self-test 1.2s；317 passed / 4 skipped、112 PASS；最慢任务 `main_g14` 16.0s） | 既有并行调度（R75 引入，本区间沿用） |
| clean 全量验证（R75 基线，本区间未回退） | 94.9s（build 77.5s / tests 15.0s / self-test 2.4s） | 既有基线 |
| 4.5.5 复打安装包（R78） | **121,041,504 B**（115.4 MiB，较旧包减 933,428 B）；部署目录 198 文件 / 168.1 MB | 新增 `Excludes` + 驱动/桥接裁剪 |
| 两仓被忽略产物清理（R78） | `vendor/` 8582 MB → 4497 MB，释放约 **4.1 GB**（旧 Python 打包 3671 MB、build-onedir 234 MB、frameseq 半成品 63.5 MB、旧安装包 116 MB 等） | 一次性磁盘清理 |

稳态开销与新增系统调用：气泡跟随在既有拖拽/移动位置刷新路径上按 30Hz 节流重算锚点，无新增常驻线程；配置外部变更不回写减少一次写盘与文件锁竞争；逐路径 CPU / 内存微基准未在本区间单独采集。

## 五、实机运行记录

| 版本 / 轮次 | 验证结果 | 来源 |
|---|---|---|
| 4.5.5（R77） | 全量构建通过；12 套 QtTest **338 passed / 0 failed / 4 skipped**；部署目录真实平台 `--self-test` **112 PASS / OK** | R77 台账 |
| 4.5.5 复打（R78） | `CODEBUDDY_SAFE_DELETE_ENABLED=0 python cpp/scripts/package_windows.py` 全流程通过（模型 SHA256 校验、部署自检 112 PASS / exit 0、ISCC 6.7.3 成功）；ISCC 压缩清单确认仅 `qsqlite.dll`、桥接 3 文件、无临时/frameseq | R78 台账 |
| 4.5.6–4.5.8（R79–R81） | 全量构建通过；`verify_all.py` 12 套 / 27 任务 **315 passed / 0 failed / 4 skipped**；自检 **112 PASS / OK** | R79–R81 台账 |
| 4.5.9（R82） | 全量构建通过；12 套 / 27 任务 **315 passed / 0 failed / 4 skipped**；自检 **112 PASS / OK** | R82 台账 |
| 4.5.10–4.5.14（R83–R87） | 全量构建通过；12 套 / 27 任务 **316 passed / 0 failed / 4 skipped**；自检 **112 PASS / OK**；R87 后旧 Python 全量不再作为仓 CI 验证项 | R83–R87 台账 |
| 4.5.15–4.5.16（R88–R89） | 全量构建通过；12 套 / 27 任务 **316 passed / 0 failed / 4 skipped**；自检 **112 PASS / OK** | R88–R89 台账 |
| 4.5.17（R90） | 全量构建通过；12 套 / 27 任务 **317 passed / 0 failed / 4 skipped**；自检 **112 PASS / OK**；2026-12-31 本机复跑 **17.3s / 317 passed / 4 skipped / 112 PASS** | R90 台账 + 本次复测 |
| 静态与台账 | `ruff check --config python/pyproject.toml .` 全净；`python scripts/ledger_index.py --check` 一致（90 轮 / 426 段）；两仓 Markdown 相对链接 0 失效 | 2026-12-31 排查 |

**无法自动验证 / 有意不做**：
- 真机肉眼验收项（逐轮登记在 R79–R90「遗留」）：菜单缩小观感、切换角色托盘图标/彩蛋头像、xiaoke 提起头顶观感、连续开关设置页后无「拒绝访问」弹窗、切换角色后暖黄/柔蓝气泡、点击后再拖动时气泡跟随。
- R78 4.5.5 安装包与 R79–R90 各版均未发 Release、未推标签；真实安装/覆盖/卸载与 C17 第四轮验收待后续打包后完成。
- 旧版 Python 全量 pytest（7517 passed / 15 skipped，收集 7532）为 R87 迁出前历史基线，迁出后共享目录仍在仓库根，直接跑 `python/` 会因缺路径失败，不作为现行验证项。

---

关联：[归档卷 R77–R90](fork-deltas-archive.md) · [台账目录](fork-deltas.md) · [交付证据纪律](../AGENTS.md) · [上一份合并报告（R74–R76）](PR-REPORT-CPP-4.5.2-4.5.4-2026-12-29.md)
