# PR 报告 · 旧名标识退役 + 随包声明对齐（4.5.18，M4-T160）

> **基线**：`a62970c9`（上一轮排查的文档校准提交）　**分支**：`main`　**日期**：`2027-01-01`
> **范围**：实现 3 文件（CMake / 热键窗口类 / 打包脚本 2 个）、测试 1 文件、许可全文 2 份（新增）、文档与配置 11 文件
> **关联**：[上一轮排查报告](PR-REPORT-AUDIT-INTEGRATIONS-CI-FOLLOWUP-2026-12-31.md) §七登记的待裁定项；台账 `docs/fork-deltas-archive.md` R90 追加

## 一、核心特性

用户口径「都改吧」——把上一轮登记为「待裁定」的旧名标识全部退役，并把 `THIRD_PARTY_NOTICES.md` 与两个 UI skill 从旧 Python 口径改成 C++ 主线。核对部署目录时另外发现一处合规缺口，一并修掉。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 旧名标识退役 | CMake 工程 / 目标名 `whale_pet_cpp` → `dsh_pet_desktop_cpp`（产物名 `dsh-pet-desktop-cpp` 一直没变）；Windows 热键窗口类 → `DshPetDesktopCppHotkeyWindow`；macOS 包标识 `cn.whalepet.cpp` → `io.github.pangbaix.dsh-pet-desktop-cpp`；`.desktop` `Comment` → `DSH Pet Desktop (C++ / Qt 6)` |
| 2 | 随包声明补漏 | 上次实际打出的部署目录里没有仓根 `NOTICE`、没有任何 Qt 许可文本，`LICENSE` 只有 Windows 安装包靠 `.iss` 补。两个打包脚本新增 `step_project_notices()`：仓根 `LICENSE` / `NOTICE` + 入仓的 Qt LGPLv3 / GPLv3 全文，缺任一即中止 |
| 3 | `THIRD_PARTY_NOTICES.md` 对齐 C++ 主线 | 节号不变、两段 MIT 原文逐字未动；各节标注适用范围，受版权语录按 C++ 实际条目（27 / 16 / 8）重列来源，新增 Qt 第 11 节，补 libvpx / winpthreads 许可全文 |
| 4 | 第三方许可原文按字节分发 | `.gitattributes` 让 `resources/rapidocr_models/**` 与 Qt 许可全文不做行尾转换（此前 Windows 检出多出 203 / 162 个 CR 字节，与声明登记的字节数 / sha256 对不上） |
| 5 | UI skill 指针 | 两个 SKILL.md 与 `visual-system.md` 改指 C++ UI；AGENTS 两条说明同步 |

**红线 / 不变量**：原作 MIT 版权与许可原文一字不改（改后与基线逐字比对一致）；产物名、安装目录、数据目录、配置文件名不变；插件仓零改动（插件对这几个标识全仓扫描 0 引用）。

## 二、修改文件说明

### 实现

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/CMakeLists.txt` | +10 / −10 | `project()` 名、主目标名（8 处引用）改 `dsh_pet_desktop_cpp`；`VERSION` 4.5.17 → 4.5.18 |
| `cpp/src/platform/win/RawInputHotkeys.cpp` | +1 / −1 | `kWindowClassName` 改新类名（热键消息窗口 `RegisterClassW` 用） |
| `cpp/scripts/package_windows.py` | +31 / −4 | 新增 `step_project_notices()`（`LICENSE` → `LICENSE.txt`、`NOTICE`、`Qt-LICENSE-LGPLv3.txt`、`Qt-LICENSE-GPLv3.txt`，缺任一 `die`）；`main()` 在 `step_files` 后调用；`step_files` 里 `THIRD_PARTY_NOTICES.md` 由「存在才拷」改为缺失即中止；模块说明同步 |
| `cpp/scripts/package_posix.py` | +7 / −3 | `step_deploy_common()` 同样把 `THIRD_PARTY_NOTICES.md` 改为缺失即中止，并调用 `pw.step_project_notices()`；`CFBundleIdentifier` 改新值 |
| `cpp/packaging/dsh-pet-desktop-cpp.desktop` | +1 / −1 | `Comment` 去旧名 |
| `cpp/packaging/Qt-LICENSE-LGPLv3.txt` | +165（新增） | GNU LGPL-3.0 全文，7,652 字节，取自 https://www.gnu.org/licenses/lgpl-3.0.txt ，sha256 `e3a994d8…f23118` |
| `cpp/packaging/Qt-LICENSE-GPLv3.txt` | +674（新增） | GNU GPL-3.0 全文，35,149 字节，取自 https://www.gnu.org/licenses/gpl-3.0.txt ，sha256 `3972dc97…b36986` |
| `.gitattributes` | +4（新增） | `resources/rapidocr_models/** -text`、`cpp/packaging/Qt-LICENSE-*.txt -text` |

### 测试

| 文件 | 增删 | 覆盖 |
|---|---|---|
| `cpp/tests/test_core.cpp` | +1 / −1 | `dshClientFakeServerResolveAndStream` 断言的请求头 `x-pet-client-version` 随版本改 4.5.18（版本 bump 的固定配套改动） |

### 文档与配置

| 文件 | 增删 | 说明 |
|---|---|---|
| `THIRD_PARTY_NOTICES.md` | +284 / −126 | 按 C++ 主线改写，见 §三 |
| `.agents/skills/qt-ui-review/SKILL.md` | +11 / −3 | 描述与指针改指 C++ UI，新增「Where to look」 |
| `.agents/skills/desktop-pet-ui-style/SKILL.md` | +8 / −8 | 构建步骤改指 `SettingsDialog::makePage` / `makeCard` / `uitheme`；截图验收改为手工实拍（C++ 主线没有页面截图脚本） |
| `.agents/skills/desktop-pet-ui-style/references/visual-system.md` | +43 / −43 | 权威来源、侧栏域（C++ 实际九页）、间距数值（`SettingsDialog.cpp` 实测）、组件映射、图标 API、验收方式全部改 C++ |
| `AGENTS.md` | +14 / −12 | 状态快照版本 4.5.18 + M4-T160 条目 + next 行；两条技能说明 |
| `cpp/README.md` | +14 / −9 | 纠正「windeployqt 附 Qt 许可声明」的错误说法；FFmpeg 许可段补裁剪版口径；打包流程补新步骤；现状标题与路线图加 M4-T160 |
| `docs/INDEX.md` | +2 / −1 | `THIRD_PARTY_NOTICES.md` 一行的分发口径；登记本报告 |
| `docs/CPP-REWRITE-AGENT-HANDOVER.md` | +1 / −1 | 当前版本 4.5.18 |
| `docs/fork-deltas-archive.md` + 再生成的 `docs/fork-deltas.md` | — | R90 追加一段 |

### 未改动（有意保留）

- 历史记录里的旧名：交接文档 §1.3 的 M3a 实测（`whale-pet-cpp 0.6.0` 是当时的真实状态）、README 文末版本注记、INDEX 对历史 PR 报告的描述、台账归档。
- `packaging/dsh-pet.iss`（旧 Python 安装脚本）仍引用旧 Python 产物名；`docs/ANDROID.md` / `docs/ONEDIR_PACKAGING.md` 仍是迁出前的旧版说明；`.gitignore` 的 `android/*` 忽略行。它们同属「旧版遗留」，这次没扩大范围。
- 桌宠仓以外零改动：插件仓不引用这些标识，按分仓纪律不动。

## 三、实现要点

- **CMake 改名的影响面**：产物名由 `OUTPUT_NAME` 决定，一直是 `dsh-pet-desktop-cpp`；改 `project()` / 目标名只影响构建目录里的中间产物名（`.vcxproj` / `.dir/` / `.slnx`）。本机 `cpp/build/` 里改名前的 `whale_pet_cpp.*` 五项旧产物已删除（都被 `cpp/.gitignore` 的 `build/` 忽略）；已打开的 VS 解决方案需要重开一次。
- **Qt 许可为什么入仓而不是从 Qt 安装目录拷**：实测本机 `F:/Qt/6.12.1/msvc2022_64`（aqt 解压）根目录没有任何 `LICENSE*` 文件，CI 的 Qt 同样来自 aqt，从安装前缀拷不可靠；gnu.org 的两份全文是规范来源，固定字节入仓最稳。
- **为什么 `step_project_notices` 顺手带 `LICENSE`**：AGPL 要求分发物附许可全文；此前 Linux tar.gz / macOS `.app` 完全没有它（只有 `.iss` 给 Windows 补）。Windows 安装目录会因此多一份与 `.iss` 同内容的 `LICENSE.txt`，内容相同，无害。
- **`THIRD_PARTY_NOTICES.md` 的事实核对**（全部脚本核对，不是凭印象）：
  - 受版权语录在 C++ 里**仍内置**：`ProactiveData.cpp` 的 `kFestivalMovie` 27 条 / `kFestivalGame` 16 条 / `kFestivalSong` 8 条，逐条在旧版三库里命中，来源表由命中结果统计（25 部电影 / 14 部游戏 / 8 首歌）。
  - 公有领域语录 `kFestivalCn` 161 条 / `kFestivalWest` 40 条，逐条是旧版两库（199 / 48）的子集。
  - 模型目录五个带摘要的文件：git 对象与工作区的 sha256 均与登记值一致。
  - `cpp/tests` 里没有断言三张受版权表存在的用例，§5.4 的剥离步骤据此写成。
- **`.gitattributes`**：仓库 `core.autocrlf=true`，文本文件在 Windows 检出为 CRLF。模型目录的 `LICENSE.txt` / `MODEL_LICENSES.md` 是上游 wheel 的逐字拷贝，声明里登记了字节数和 sha256——检出后被改了字节，随包分发的那份就不是「原样」。设 `-text` 后重新检出，两文件回到 11,422 / 8,398 字节、sha256 与登记值一致。

## 四、性能分析

**方法（可复现）**：`python cpp/scripts/verify_all.py`（仓根，16 线程并行）　环境：Windows 10.0.26300 / VS 2026 MSVC / Qt 6.12.1 / 16 核

| 指标 | 实测 | 归属 |
|---|---|---|
| 全量验证（改名 + bump 后首次，含 CMake 重新生成 + `ClientVersion.h` 相关文件重编） | build 44.5s | 一次性 |
| 全量验证（复跑，含 `test_core.cpp` 重编） | build 30.0s / tests 15.1s / self-test 1.1s，total 46.3s | 既有流程，与 R75 以来的 17–31s 增量口径同量级 |
| `--self-test` 单独三次 | 112 PASS，1.08 / 1.06 / 1.06s（均值 1.07s） | 稳态，与 4.5.4 起的 0.93–1.1s 一致 |
| 主程序大小 | 5,414,912 字节 | 常量字符串变化：类名 25 → 29 字符（UTF-16，+8 字节），工程名 14 → 21 字符 |
| 打包新增步骤 | 4 次 `copy2`，共 81,301 字节（`LICENSE.txt` 34,523 + `NOTICE` 3,977 + Qt 两份 7,652 / 35,149） | 只在出包时执行一次 |

**结论**：① 稳态开销无变化——运行期代码只改了一个常量字符串，`--self-test` 三次计时与改前一致；② 新增路径只有打包期的 4 次文件拷贝（约 81 KB），每次出包一次；③ 没有新的系统调用 / 网络 / 磁盘 / 线程；④ 内存与缓存无增长。

## 五、实机运行记录

本机 Windows，Qt bin 加入 `PATH`，`QT_QPA_PLATFORM=offscreen`：

```text
> dsh-pet-desktop-cpp.exe --version
dsh-pet-desktop-cpp 4.5.18            rc=0

> dsh-pet-desktop-cpp.exe --self-test  ×3
112 PASS  rc=0  1.08s / 1.06s / 1.06s

产物字节扫描（cpp/build/Release/dsh-pet-desktop-cpp.exe）：
  UTF-16 "DshPetDesktopCppHotkeyWindow"  存在
  UTF-16 "WhalePetCppHotkeyWindow"       不存在
  ASCII  "dsh_pet_desktop_cpp"           存在 / "whale_pet_cpp" 不存在
  ASCII  "4.5.18" 存在 / "4.5.17" 不存在
```

- **前提的现场复现**：上次实际打出的 `cpp/build/deploy` 顶层文件为 `FFmpeg-LICENSE.txt`、`ONNXRuntime-LICENSE.txt`、`ONNXRuntime-ThirdPartyNotices.txt`、`THIRD_PARTY_NOTICES.md` + 7 个 Qt6 DLL + FFmpeg / ONNXRuntime DLL——没有 `NOTICE`、没有 `LICENSE*`、没有任何 Qt 许可文本；Qt 前缀根目录列出来也没有 `LICENSE*`。
- **打包步骤的实机验证（函数级，临时目录充当 `deploy`）**：`step_project_notices()` 输出 `LICENSE.txt` 34,523 B、`NOTICE` 3,977 B、`Qt-LICENSE-LGPLv3.txt` 7,652 B、`Qt-LICENSE-GPLv3.txt` 35,149 B，与仓根文件和下载件逐字节一致；把 `NOTICE` 藏掉后再次调用 → `SystemExit(1)`，stderr「随包声明缺失：…\NOTICE」。
- **无法在本机自动验证的部分**：热键窗口类名只在注册了 Raw Input / `RegisterHotKey` 的真实桌面会话里由系统使用，offscreen 自检不建这个窗口——所以用产物字节扫描代替；macOS `.app` 的 `Info.plist` 与 Linux tar.gz 只能由 CI 出包，本次没有触发手动 CI。
- **没有做的**：没有跑完整的 `package_windows.py`（会产出 4.5.18 安装包，用户口径是这次不打包发布）；用户可见行为无任何变化（改名都是内部标识），没有需要人眼确认的界面改动。

## 六、测试与验证

| 门 | 命令 | 结果 |
|---|---|---|
| 全量 | `python cpp/scripts/verify_all.py` | build 30.0s / **12 套 / 27 任务 / 317 passed / 4 skipped** / 自检 **112 PASS** |
| 静态检查 | `python -m ruff check --config python/pyproject.toml .` | All checks passed |
| 脚本语法 | `python -m py_compile` 两个打包脚本 | 通过 |
| 打包步骤 | `step_project_notices` 临时目录正例 + 缺 `NOTICE` 反例 | 通过 / exit 1 |
| 许可原文 | 两段 MIT 与基线逐字比对；LGPL / GPL 与 gnu.org 下载件 sha256 比对 | 一致 |
| 语录条目 | C++ 五张表逐条对旧版五库 | 全部命中，条数 161 / 40 / 27 / 16 / 8 |
| 台账 | `python scripts/ledger_index.py --check` | 一致 |
| 旧名残留 | 现行文件全仓扫描 | 仅剩有意保留的历史记录与本报告的改名说明 |
| 断链 / 敏感值 | 改动文档的相对链接检查、用户名 / 密钥模式扫描、`git diff --check` | 310 条相对链接 0 失效（INDEX 一条 `%43` 编码链接解码后存在，既有项）；敏感值 0 命中；`git diff --check` 干净；台账 90 轮 / 431 段 |

## 七、已知限制与后续

- 完整打包流程（windeployqt → ISCC）没有实跑，下次出 4.5.18 包时请确认部署目录顶层多了 `LICENSE.txt`、`NOTICE`、`Qt-LICENSE-*.txt` 四个文件；Linux / macOS 的落点（tar.gz 包根 / `.app/Contents/Resources/`）待手动 CI 确认。
- macOS 包标识换成 `io.github.pangbaix.dsh-pet-desktop-cpp` 是命名决定（GitHub 主页式反向域名，仓库没有自有域名）；想换别的只需改 `package_posix.py` 一行。此前没有发布过 macOS 包，不存在标识迁移问题。
- Qt 库内含的第三方组件（zlib / libpng / HarfBuzz / FreeType / SQLite 等）只给了「见 Qt 源码树 `LICENSES/`」的指引，没有把它们的声明全文随包——这需要从 Qt 源码包逐个提取，本次没做。
- 旧版遗留（`packaging/dsh-pet.iss`、`docs/ANDROID.md`、`docs/ONEDIR_PACKAGING.md`、`.gitignore` 的 android 行）未动，是否清理由用户决定。

## 八、风险与回滚

- 影响面：运行期只多了一个常量字符串的变化；打包脚本变严（缺声明即中止），只会在声明文件确实缺失时暴露问题，不会静默出残包。
- 没有新增配置键，没有数据迁移。
- 回滚：`git revert` 本提交即可，无落盘状态。构建目录会重新生成 `whale_pet_cpp.*` 产物（旧名的中间产物已清理，回滚后自然重建）。
