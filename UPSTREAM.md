# UPSTREAM · 来源说明与独立重构政策

> 本项目基于原作作品用 C++ 重构（当前主线 `cpp/`），独立维护，不跟随原作更新。
> 原作的 MIT 版权与许可声明按许可要求原样保留在 `NOTICE` 与 `THIRD_PARTY_NOTICES.md` 第 0 节。

## Remote 布局（本仓库根，工作区里在 `vendor/dsh-pet-indesktop/`）

```
origin    = https://github.com/PangBai-x/dsh-pet-desktop-cpp  ← 我们自己的仓库（2026-12-29 由 dsh-pet-indesktop 改名；本地目录仍为 vendor/dsh-pet-indesktop）；只往这里推，只推 main、不推标签
upstream  = 原作仓库（本地仅作历史溯源；只 fetch 做对比，永不 merge、永不 push）
```

- 基座：原作 `v4.4.0` 标签（`59c8bda3`）+ 1 个 `update.json` 元数据提交（`34d810b1`）是 fork 起点；仓库历史已于 2026-12-22 重置为以单条 AGPL 初始提交为根继续演进，旧历史仅保留在本机 `backup/pre-agpl-history` 备份分支（不推送），完整变更流水见本仓 `docs/fork-deltas-archive.md`（归档卷）。
- **不推标签（发版 tag 例外）**：本地有 18 个历史 `v*` 标签；另有 `assets-v1` / `desktop-pet` 两个非版本标签（旧自建发布标签 `v4.4.61` / `v4.4.65` / `v4.4.72` / `v4.4.77` 已随旧 Release 删除）。本仓目前**没有**按 tag 自动构建的工作流（旧版 Python 的三条 `build-*.yml` 已于 R87 随 Python 代码移出；C++ 的 `cpp-build-platforms.yml` 仅手动触发），发版仍走「显式建 tag + Release」——所以只有**发版**时才主动推自建 tag，平时一律只推 `main`。
- **永不执行 `git merge upstream/main`**。原作有新修复时：`git fetch upstream` → `git diff upstream/main -- <我们动过的路径>` → 手动摘取需要的补丁。
- **`upstream` 的 push 地址已置为不可用**（`git remote set-url --push upstream DISABLED_never_push_upstream`，2026-12-14），误推会直接被 git 拒。这是**本地 `.git/config` 设置，不入库、不随 clone 传播**——新 clone 或 GitHub Desktop 缓存的那份要自己设一次；纪律本身仍是「永不 push upstream」。

## 改动约束（台账与版本规则）

- 改动尽量集中在少数模块（C++ 主线 `cpp/src/`；旧 Python 参考实现仅本地 `python/` 保留，对应 `python/pet/chat/`、`features.py`、设置页、菜单）；避免大改目录结构。
- **每改一处就记一笔**——写进 `docs/fork-deltas-archive.md`（归档卷）里所属的轮次条目末尾（写成 `**R<n> / <日期> 追加：标题**`，不占号；D 编号已冻结在 D190），再跑 `python scripts/ledger_index.py` 刷新目录 `docs/fork-deltas.md`（按模块一句话：改了什么、为什么）。半年后 `git diff` 全是噪音，只有这份清单还能用。**台账随桌宠仓走（R29 / 2026-12-17 起）**：改桌宠只动本仓；插件 / 主仓文档侧改动记 `dsh-pet-suite` 仓的 `docs/pet-suite-changes.md`，不再写这里。
- 版本号方案：`v4.5.N`（2026-12-28 起，C++ 主线首个统一版本为 `4.5.0`；此前历史版本为 `v4.4.N`，更早写作 `v4.4.0-whale.N`，对照 `whale.N` = `4.4.N`）——第三段 N 是变更序号，每合并一笔功能改动 +1；三段各自是十进制整数、不进位（4.5.99 之后是 4.5.100）。桌宠与 C++ 实现共用同一个版本号（仓库内以 `cpp/CMakeLists.txt` 为准，与仅本地的 `python/pet/__init__.py` 同步），不再维护独立的 C++ 版本号。
- 保留原作 `LICENSE` 的 MIT 版权与许可声明（`MIT` 硬要求：原样保留在 `NOTICE` 与 `THIRD_PARTY_NOTICES.md` 第 0 节），发布物注明基于原作作品用 C++ 重构及当前仓库地址。

## 许可证

原作为 **MIT**（Copyright (c) 2026 Merzlin），其版权与许可原文保留在仓根 `NOTICE` 与
`THIRD_PARTY_NOTICES.md` 第 0 节（MIT 硬要求，不得删改）。本项目的衍生部分自
**v4.4.82** 起改按 **AGPL-3.0-or-later** 发布（仓根 `LICENSE` + `NOTICE`），
与主仓 `dsh-pet-suite` 一致。v4.4.77 及更早的旧 Release 与旧 tag 已删除，
仓库历史已于 2026-12-22 重置为以单条 AGPL 初始提交为根继续演进（用户确认旧版均为自建测试
下载）；原作 MIT 声明仍原样保留。第三方素材与组件（如角色动画素材 CC BY-NC-SA 类、xiaoke 素材包
CC BY-NC-SA 4.0）保留各自许可，不在 AGPL 授权范围内；详见 `THIRD_PARTY_NOTICES.md`。
发布物须随包携带 `LICENSE` / `NOTICE` / `THIRD_PARTY_NOTICES.md` 并注明基于原作作品用 C++ 重构及当前仓库地址。
