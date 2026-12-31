# 鲸鱼娘桌宠 · C++ (Qt 6) 重构版

这里是桌宠本体的 C++ / Qt 6 实现（**当前发布主线**；插件 `dsh-pet-suite` 不在此范围）。
旧 Python 版已移出 git，仅保留在本地工作区 `python/`（与 `cpp/` 同级，被 `.gitignore`
忽略）作对照与参考，以后本仓库只提交 C++ 版本；本目录独立 CMake 工程，构建与运行期
数据/配置/日志/单实例锁全部分开，互不干扰。

## 现状（M4-T160：旧名标识退役与随包声明对齐（4.5.18）——CMake 工程 / 目标名 `whale_pet_cpp` → `dsh_pet_desktop_cpp`（产物名 `dsh-pet-desktop-cpp` 不变）、Windows 热键窗口类 `DshPetDesktopCppHotkeyWindow`、macOS 包标识 `io.github.pangbaix.dsh-pet-desktop-cpp`、`.desktop` `Comment` 改 `DSH Pet Desktop (C++ / Qt 6)`；打包脚本补带仓根 `LICENSE` / `NOTICE` 与 Qt LGPLv3 / GPLv3 全文（此前部署目录两者皆无），`THIRD_PARTY_NOTICES.md` 按 C++ 主线改写并新增 Qt 第 11 节，`.gitattributes` 让第三方许可原文不做行尾转换，两个 UI skill 指针改指 C++ UI；十二套 317 passed、自检 112 PASS；M4-T159：气泡随桌宠拖动跟随（4.5.17）——旧版 `SpriteBubbleFollower` 在拖拽中每帧重算锚点并 `reposition()`；C++ `PetWindow::setDrawDelta` / `syncPositionNow` 虽调 `moveAnchor`，但 `SpeechBubble::moveAnchor` 用缓存的 `m_anchorRect` 定位，拖拽期未刷新导致气泡停在原地；新增 `syncBubbleAnchor()` 先刷新 `visibleContentRect()` 再 `moveAnchor`，三处移动路径统一调用；`test_core` 新增 `bubbleFollowsPetWindowDrag`；十二套 317 passed、自检 112 PASS；M4-T158：自言自语气泡方案收敛与角色绑定（4.5.16）——`core/BubbleStyle` 预设只保留暖黄 `classic_top` / 柔蓝 `soft_blue_top`，删除纸感卡片/深色玻璃/吐气水泡三个选项；新增 `follow_theme`「跟随角色主题」并设为默认（`effectiveStyle` 把 dafeiyu 系绑定柔蓝、xiaoke 及其他绑定暖黄，显式选具体方案不被覆盖）；设置页下拉三项，`PetWindow` / `QuickChatBubble` 统一按角色解析下发；十二套 316 passed、自检 112 PASS；M4-T157：外部配置变更不再回写，根治「拒绝访问」弹窗（4.5.15）——`settings_process_isolation=true` 下独立设置进程写盘后，主进程 `ConfigWatcher` 热重载再无条件 `save()` 回写，撞写句柄导致 `QSaveFile::commit` 返回 `PermissionsError` 并弹「桌宠 · 保存失败」；`AppController::applySettings` 增 `persist` 开关，外部变更/重置/导入只应用不回写；`ConfigStore::save` 对 `open`/`commit` 的 `PermissionsError` 统一 5 次 40–200ms 退避重试；十二套 316 passed、自检 112 PASS；M4-T156：旧版 Python 代码移出 git（4.5.14）——旧版 Python 桌宠代码从仓库根迁到本地工作区 `python/`（与 `cpp/` 同级，`.gitignore` 忽略），git 删除已提交的 `pet/` / `tests/` / `tools/` / `android/` / 根 Python 脚本与打包配置 / Python CI 工作流；C++ OCR 依赖的 `resources/rapidocr_models` 连同共享 `assets/`、台账 `docs/`、`packaging/`、`integrations/`、`packs-index.json`、C++ CI 与 `scripts/ledger_index.py` 保留在根；以后只提交 C++ 版本；十二套 316 passed、自检 112 PASS；M4-T155：按用户裁定改回 xiaoke 原拖拽动作（4.5.13）——撤销 M4-T153 的 `CharacterLibrary::replaceCroppedDragClip()` 自动替换，继续用包内原「拖拽悬空_临时版_原片头发出框」，中段头顶平切暂不处理、后续再说；`test_core` 改为 `xiaokeOriginalDragClipKept`；M4-T154 配置保存拒绝访问有界重试保留；十二套 316 passed、自检 112 PASS；M4-T154：配置保存偶发「拒绝访问」有界重试（4.5.12）——`ConfigStore::save` 在 `QSaveFile::commit` 原子替换遇 Windows `PermissionError`（外部读取/杀软扫描/并发重启）时做 3 次 40/80ms 退避重试，避免误弹「桌宠 · 保存失败」通知，配置本身未损坏；十二套 316 passed、自检 112 PASS；M4-T153：xiaoke 提起头顶缺失真正根因——拖拽源素材平切（4.5.11）——逐帧复核发现 xiaoke 的「拖拽悬空_临时版_原片头发出框」中段 f_0021..f_0106 在源帧 y=94 处被平切（顶行约 60px 实色，头顶圆弧缺失），属于**素材问题**而非窗口大小/贴边钳制；`CharacterLibrary::replaceCroppedDragClip` 在包/内置树加载后把该已知被裁拖拽片换成同包完整的「左转漂浮前进」（头顶圆润、发丝飘起），回退 R82/R83 两轮无效的 `PetWindow` 贴边余量改动；`test_core` 新增 `xiaokeCroppedDragClipReplaced`；十二套 316 passed、自检 112 PASS；M4-T152（已被 T153 取代）：拖拽贴边安全余量修复 xiaoke 头顶裁切（4.5.10）——R82 只按「当前帧」可见轮廓并集，物理拖拽在 drag 帧加载前已按待机口径定住位置，提起贴屏幕上沿时 drag 帧头顶仍高出 body_box 10 画布像素被裁约 6–7px；改为拖拽/抛掷钳制时仅把贴边矩形**上沿**预留 16 画布像素余量并取当前帧可见轮廓更高上沿（左右/底部保持 body_box 不变，不破坏贴左右与贴地口径）；`test_core` 新增 `xiaokeDragClampKeepsVisibleHeadOnScreen`；十二套 316 passed、自检 112 PASS；M4-T151：对话窗 UI 收口与拖拽头顶不裁（4.5.9）——左上角品牌名去掉圆形姓氏徽标；「附件…」改成 29×29 加号图标按钮（无文字、跟随主题变色）；删除麦克风左侧的「停止」按钮（原用于中止 AI 生成，置灰时看起来像普通文字、不似按钮）；每条助手回复下方改旧版喇叭图标按钮（朗读中换「喇叭+叉」）；`PetWindow` 拖拽/抛掷贴边钳制改用「身体框 ∪ 当前帧可见轮廓」，修复 xiaoke 提起到屏幕上沿时头顶比 body_box 高 10 画布像素被裁的问题；一并落地此前在途的对话窗 D97 旧版对齐改动；十二套 315 passed、自检 112 PASS；M4-T150：配图池目录改名与 xiaoke 透明图标（4.5.8）——dafeiyu 系配图池目录 `assets/big_blue_fat_fish` 改名 `assets/dafeiyu`（`FunEntry` 池名 / 内置头像 `dafeiyu/ojingjing.jpg` / `Config` 默认头像 / 设置页提示 / 打包脚本 / `.gitignore` / README 同步，不留旧目录兼容）；`assets/xiaoke` 原图抠掉绿幕改透明背景 RGBA 并重新生成 16–256 透明多尺寸 `icon.ico`（托盘图标不再带绿底）；十二套 315 passed、自检 112 PASS；M4-T149：配图池文件夹分类（4.5.7）——`core/FunEntry` 改为文件夹分类：dafeiyu 系（dafeiyu / dafeiyu-2.0.0 …）用 `assets/dafeiyu`，xiaoke 系用 `assets/xiaoke`，未指定角色用 `assets/other`，`assets/General` 为所有角色共用池且是「互动-图片目录」「弹窗图片目录」默认值（`self_talk_image_dir` / `menu_easter_egg_image_dir` 默认 `assets/General`）；角色池有图时与 General 合并取图；旧配置里已保存的「厉害了我的鲸」标题自动迁到新默认；新增 `assets/xiaoke`（小克原图 + 16–256 多尺寸 `icon.ico`，托盘/窗口图标与 dafeiyu 一致）、`assets/other`、`assets/General`；`PetWindow` 托盘图标改用 `QIcon` 保留多尺寸；十二套 315 passed、自检 112 PASS；M4-T148：彩蛋/气泡配图按角色包隔离、托盘图标随角色、菜单收紧（4.5.6）——`core/FunEntry` 新增 `characterImageDir` / `characterAvatarPath`：旧全局池 `big_blue_fat_fish` 只属 dafeiyu，其他角色只取自己角色包的 `artwork` / `images` / `fun`（无图 = 纯文本，绝不跨角色回落），显式自定义目录仍尊重；`PetWindow::refreshTrayIcon` 按角色包图标（用户包活动版本 → 用户角色目录 → 内置角色目录 → pack_previews → 全局 icon.ico）刷新窗口/托盘图标，`applyConfig` 与 `AppController::applySettingsInternal` 同步托盘；彩蛋入口「厉害了我的鲸」改名「厉害了我的宝」（22 处）；菜单默认圆角 12→10、字号 13→12、行高/内边距/图标槽位 18→16 收紧，彩蛋首项 39×224→34×200；dafeiyu 2.0.0 包实测已生效（`active.json` → `2.0.0-base-640x360` 走帧序列，日志「当前素材不是传统 videos 树」）；十二套 315 passed、自检 112 PASS；M4-T147：未安装 DSH 直接提示不装（4.5.5）——`DshBridge` 新增 `hasDshProfile` / `detectDshOnline` / `hasDshInstalled` / `missingDshHint` 前置门；`ensureProfile` 补出的空壳 profile 带 `xDshPetPlaceholder` 标记（旧空壳按占位 patch + 无 lockfile/node_modules 识别），不再被当成已安装 DSH；`installBridge` 未检测到 DSH 时直接返回中文提示，不补空壳 profile、不解析 pnpm、不跑安装；`AppController::onDshBridgeToggle` 确认后同步检测并弹气泡「未检测到本机安装或运行 DSH…」+ 回滚开关，不弹「正在安装」；十二套 338 passed、自检 112 PASS；M4-T146：自检提速与慢点计时默认输出（4.5.4）——自检只构造一个 `PetWindow` 实例并复用主窗素材索引（去掉独立 `CharacterLibrary::load` 与 `captureWindow` / `schedulerWindow` 两次重复窗口构造），自检 2.4s → 0.93s（112 PASS 不变）；自检默认打印相邻检查 ≥100ms 的慢点与总耗时（`PET_SELFTEST_TIMING=0` 关闭）；改 2 个源文件的增量全量 31.4s；M4-T145：全量验证提速（4.5.3）——MSVC `/MP` + `pet_cpp_core` 预编译头 + MSBuild 工程级并行，新增 `cpp/scripts/verify_all.py`（增量 17s / clean 全量 95s，原约 7 分钟）；`test_core` 钥匙串测试改进程号隔离以支持分组并行；M4-T144：移除全部旧 Python 版兼容逻辑，C++ 为全新独立产品（4.5.2）——删除旧配置导入/旧角色根扫描/旧角色 id 迁移/旧变体自启与卸载清理清单，同步测试与文档；M4-T142：统一产品版本号并从 4.5.0 开始（4.5.0）——C++ 已是完整主线，退役独立的 C++ `0.15.x` 版本线，`pet/__init__.py` 与 `cpp/CMakeLists.txt` / 安装包 / 关于页 / 请求头 / 更新检查统一读 `4.5.0`；此前历史版本仍为 `4.4.N`；M4-T141：来源表述改为「基于原作作品用 C++ 重构」与作者账号去掉原作者链接（4.4.228）——C++ 与旧版 Python 作者账号都只保留机主三行，`SettingsSectionGuide` / `settings_page_guide` 同步，README / `UPSTREAM.md` / `NOTICE` / `THIRD_PARTY_NOTICES.md` / AGENTS 改写表述并保留 MIT 许可原文；M4-T140：文档表述去上游化（4.4.227）——README 顶部改以 C++ 主线为口径并把历史版本/来源说明归档文末，AGENTS 标明 `cpp/` 为主线、Python 规则仅改 `pet/` 时适用，本文件与 `AuthorAccounts` 注释措辞修正（无行为变化）；M4-T139：第十四轮残余差距 3 项收尾（4.4.226）——`core/AgentEventProtocol` 事件载荷有界裁剪（16KB 预算/2000 字符/64 下限/深度 5·12/语义键保护/语义超限拒收，接入监视器 `recordObserved` 边界）/ `MediaCache` 媒体元信息跨运行磁盘缓存（`%TEMP%/dsh-pet-media-meta-cache.json`、mtime+size key、512KB LRU、20000 上限、死条目清扫、1s 文件锁、写前重读合并、原子替换，接入 `WebmClip`）/ `agent_link.thinking_text(s)` 旧配置兼容（custom 预设 → 旧自定义 `{name}` → 大肥鱼/深度烧烤默认）；M4-T138：第十三轮残余差距 D1–D3 收尾（4.4.225）——`PetWindow` 抛掷飞行期气泡门禁（起飞静默收气泡、飞行期统一禁弹、提醒队列不丢、落地补投）/ 普通拖拽 8ms 合帧与 moveEvent 0ms 同帧合并（起手+松手关键帧强制同步）/ macOS 关闭「显示 Dock 图标」气泡+托盘恢复提示；十二套 338 passed；M4-T137：实机部署验收与帧序列供给诊断日志（4.4.224）——真实 Windows 平台 deploy `--self-test` 124 PASS + perf/mem 观测落盘；隔离环境首次启动 5s 排期、24s 发布 241 帧待机世代；`AppController` 补排期/检查/跳过/空闲 qInfo 诊断；M4-T136：帧序列首跑自动供给（4.4.223）——新增 `core/FrameseqProvision` 移植旧版 `frameseq_provision.py`（源 sha256 世代目录、递归扫描/采纳闸门、plan 供给序、迁移配额与 120s 起手上限、退避表、磁盘余量、`.converting.lock` 与有界重试、退役标记/宽限清扫/在用保护、原子发布回滚、白底反解 v6 与 Pillow 精确盒滤波收色、进程内 libvpx-vp9 解码+Qt WebP 无损编码），`AppController` 启动 5s 后后台供给并可取消/重试，完成后 `PetWindow::rescanFrameseq()` 刷新；M4-T135：macOS Dock 重新激活恢复与置顶层级重放（4.4.222）——`macwindow::scheduleNativeWindowHints` 0/40/160ms 延迟重放原生 level/hides/Spaces、`PetWindow` 菜单关闭与 `applicationStateChanged` 后置顶恢复、`DockReactivateGate` 隐藏后 Dock 激活一次性恢复；M4-T134：AC / 电池分档 tick governor（4.4.221）——新增 `core/TickGovernor` 移植旧版四档闲置降档状态机（T0/T1/T2/T3、400ms 动能尾巴、800ms 降档滞回、可注入时钟）、Windows `GetSystemPowerStatus` 电源映射与 5s 懒缓存（未知/异常按 AC）、V-6 tick 间隔公式、AC 下 T1 满速 / 电池 T1 保持 42ms；M4-T133：性能诊断与卡顿监控（4.4.220）——新增 `core/PerfStats`（默认关闭、`PET_PERF_STATS` / `PET_PERF_STATS_FILE`、线程安全快照/JSON/日志、退出自动 dump）、`core/MemDebug`（`DSPET_MEM_DEBUG`、计数/采集器/弱 reader 探针/60s ticker、进程内存与媒体采集器）与`core/GuiStallSampler`（50ms 环形活动样本、冻结窗口过滤/压缩、观测模式看门狗），`ClipPlayer`/`MediaCache`/`PredictivePrewarm`/`PetWindow` 接入性能与内存打点；M4-T132：多屏错峰走廊与贴边（4.4.219）——`core/WindowPlacement` 新增多屏桌面快照/包围矩形/屏幕带 `bandBounds`/`QRegion` 覆盖判定/最近屏吸附/常规域与走廊域落位/抛掷活动区，`PetWindow` 拖拽与抛掷穿空洞走廊、松手/落地/弹弓取消吸附最近屏、多屏 `isAtGround` 与每 tick 抛掷带刷新；M4-T131：流式回复打字机（4.4.218）——`ChatWindow` 新增 18ms 打字机定时器、待排空增量/权威全文缓冲与自适应 1–10 码点出字，`finishAssistantReply(reason, finalText)` 公共前缀对齐与排空后收尾，`cancelled/error/clear/done` 停表清缓冲，流式慢 Markdown 渲染 50–250ms 节流并完成冲刷；M4-T130：预测预热 / 后台预热管线对齐（4.4.217）——新增 `core/PredictivePrewarm` 移植旧版 `pet/predictive_prewarm.py`（30/10/40/20 掷骰、帧驱动提前触发与消费、divisor 修正、move 撞名豁免），`ClipInfo`/`ClipPlayer` 暴露 `frameCount` 与 `lastFrameIndex`，`MediaCache` 高优首帧 pinned，`PetWindow` 接入帧驱动预测/预热/消费与后台高/低优先级预热队列（3 worker 错峰、2s 低优单 worker、交互让路 50ms 重排、隐藏暂停/恢复、代次取消、full/balanced/minimal 策略）；M4-T129：DSH 桥接增强 PATH 发现（4.4.216）——新增 `core/NodeRuntime` 移植旧版 `pet/node_runtime.py`（Windows 注册表最新环境/PATH 与 `%VAR%` 展开、nvm/nvm-windows/fnm/volta/bun/yarn/pnpm/scoop/choco 目录、POSIX 前置/Windows 进程优先顺序、静态与真实全局 node_modules 根），`DshBridge` 用增强 PATH 发现 node/pnpm、补全全局根布局与目录提示、子进程继承增强 PATH；M4-T128：气泡平滑移动 / 翻页淡入淡出 / 呼吸轮廓校正（4.4.215）——`SpeechBubble` 离散修正 260ms OutCubic 滑动（连续跟随直移）、翻页 110ms 淡出→换字与圆点→150ms 淡入并在换内容/隐藏时打断复位、`core/BubbleStyle::breathSurfacePath` 按绘制轮廓包围盒做 `visual_gap=7` 位置修正与高过可用区顶边夹取；M4-T127：右键菜单避宠落位 / 滑入动画 / 预热让路（4.4.214）——新增 `core/ContextMenuPlacement` 复刻旧版 `pick_context_menu_position` / `_clamp_menu_rect` / 滑入起点（右→左→四角最小重叠、LTR），`PetWindow::showContextMenu` 按可见角色轮廓避让摆放、140ms OutCubic 滑入、菜单期间 `MediaCache` 交互让路闸门并跳过预热计时；M4-T126：对话窗靠宠打开 / 跟随布局（4.4.213）——新增 `core/ChatPlacement` 复刻旧版 `pet/chat/geometry.py`（右/左/下/上四向候选、夹进工作区、最小重叠/位移兜底、紧凑屏收窄宽度），`PetWindow::visibleContentRect` 按当前帧 alpha≥16 求可见角色包围盒并映射屏幕，`ChatWindow::positionNearPet` 打开即靠宠摆放、跟随移动 40ms 去抖重摆；M4-T125：点击 / 弹弓回弹 Q 弹挤压动画（4.4.212）——`core/Squash` 纯函数复刻旧版 `_squash_geometry` / `_slingshot_geometry`（底中锚定 220ms 压扁回弹、中心锚定弹弓回弹、bounds 夹取），`PetWindow` 点击回应启动挤压、弹弓发射/取消（恢复拖拽 / 回锚点）按拉拽进度启动回弹，绘制与 alpha 命中共用当前挤压矩形；M4-T124：第十三轮旧版差距 P3 非 Windows 快捷键提示与禁用（4.4.211）——`hotkey::platformSupported()` 仅 Windows 为真；非支持平台设置页显示旧版「当前系统不支持系统级快捷键」提示并禁用五个热键录入/录制/清除控件，既有配置值保持可保存；M4-T123：右键菜单两项按配置状态显示「关闭语音报时/启用语音报时」「关闭节日提醒/启用节日提醒」，勾选态与既有开关行为保持；M4-T122：节日提醒页自定义中文/西文文案与「立即试听」收进默认折叠组（标题「自定义文案（折叠）」、展开/收起按钮），搜索命中组内控件自动展开；M4-T121：`ChatWindow` 为待发送图片记录与附件平行的规范源路径列表，图片/文本重复路径（canonicalFilePath / 绝对路径、`./` 别名）直接忽略且不占额度，移除/清空同步维护路径表；M4-T120：共用 `loadMoveStrides` 同时服务传统树与角色包 sidecar：数值项 / `{"stride": 数值}` 对象项都收步幅，曲线仅收合法列表（>=2 个有限数、落在 [0,1]、单调不减、首 0 尾 1）；M4-T119：`CharacterLibrary` 递归扫描 frameseq 世代目录，按源 webm sha256、编码档、meta 戳与磁盘帧数校验后给传统 webm 树 clip 填 `sequencePath`（保留源 `path` 供缩略图与 webm 回退，播放/预热/探测走 `playbackPath()`）；`FrameSeqClip` 缺/坏 meta 或非法字段回退 24fps + `f_*.webp` glob；M4-T118：ChatLink 带来源副标题/分源配色的气泡处理器与 `showSpeechBoundBubble` 共用末句念完收起口径，live 回复在 speak 且会真的朗读时绑定、主动搭话气泡挂「主动搭话」副标题，朗读投喂返回是否入队且失败即解绑，普通 8s 气泡兜底；M4-T117：无边框自绘可拖拽标题栏（双击最大化/还原）、最小化/关闭按钮、四边四角缩放与 QSizeGrip、现代侧栏改名/删除/清空 + 经典模式新建/改名/删除/清空（DSH 托管会话提示）、多选批量删除；M4-T116：第十三轮旧版差距 P2 功能激活设置投影与独立设置进程冻结（4.4.203）——`freezeForSettingsProcess` 按主配置待生效集冻结（未判定回退 `DSH_PET_FEATURE_SNAPSHOT` / 新装升级判定，只读不写盘）、`pendingEnabled` 与 `isActive` 同源、主进程拉起设置进程透传冻结快照、启动不再主动写盘；设置页文件解读未激活不构造卡片且不写键、Agent 联动未激活不写 `agent_link` 且不触桥接、功能页 staged 写回仅在变化时提交并保留未知 ID、live/agent_link 卡片归位 DSH 连接/Agent 联动页；M4-T115：第十三轮旧版差距 P2 4 项收尾（4.4.202）——多待机动画池（`idle/` 多条全进池，随机待机避开当前，动画菜单按待机分类列出全部）/ 抛掷飞行期动画速率叠加用户播放速率（8ms 物理子步、低速暖片段切换与落地复位、GIF 逐帧延时计时）/ GIF 逐帧延时（`QImageReader::nextImageDelay` 经 `GifDecoder` 与 `ClipPlayer` 帧队列生效）/ manifest 分类字段与扁平目录关键词兜底（根目录未分类片段进随机池）；M4-T114：第十二轮旧版差距 P1 3 项收尾（4.4.201）——窗口按身体框贴边落位（虚拟位置 + 绘制偏移，窗口留屏内、角色身体可贴四边；头顶余量/缩放/探头/抛掷/拖拽/自动走动统一走虚拟帧坐标）/ 菜单布局编辑器删除子菜单时子项保留并上移到父菜单 / 并发审批与问题提醒按来源+会话+同字段身份精确收尾（识别 `approval/resolved`、`interaction/resolved(kind)`、`user_action`，多候选与无身份歧义不批量误关）+ 桥接已知事件补全；M4-T113：第十一轮旧版差距 4 项收尾（4.4.200）——配置目录跨进程写锁（`.config-write.lock` + 锁内三路合并，独立设置进程与主进程不再互相覆盖）/ macOS Dock 右键菜单（`QMenu::setAsDockMenu` + 动态主窗解析）/ 托盘与右键菜单点外部关闭守卫（D54/D56）/ GIF 形象播放路线（`QImageReader` 逐帧 + `CharacterLibrary` 扫描 `*.gif`）/ 修正抽签卡片过期口径；M4-T112：第十轮旧版差距 4 项收尾（4.4.199）——逐事件自定义台词文本框（折叠组 + JSON 双向同步 + 搜索自动展开）/ 台词预缓存 `DSH_PET_TTS_URL` 本地情绪音色服务尝试链（`/health` + `/tts` + `pickVoice` + 经典 wav 缓存 + 离线落回 EdgeTts）/ 设置页独立进程隔离（`--settings` / `settings.lock` / 重置指令 / 热重载）/ 设置搜索别名补齐与「开机启动」重复清理；M4-T111：第九轮旧版差距全量收尾（4.4.198）——旧版 config-slot-0.json 每宠档案导入 / 嵌套键展平与 0–1 音量换算 / 导入自启同步 / 重置保留身份并复位角落朝向 / 录音听写状态与取消按钮/关窗收口/录音期全局 TTS 抑制 / 发送前槽位强制解析与激活/连接刷新 / 工具块换行 / 回复朗读来源优先级队列 / 报时与每日一签预合成 / 识屏暂停 / 天气城市编码清理 / 台词模板完整元数据+空白脚手架导出+自定义导入 / 设置搜索别名与 ↑↓ 导航 / 自言自语配图目录回退 / 隐藏托盘提示 / 窗口置顶设置行 / 聊天侧栏开关 / 快捷聊天气泡样式预设；M4-T110：第八轮旧版差距 B5–B12（4.4.197）——聊天输入框多行/IME 守卫/粘贴启发式/文件 URL + 附件逐项 chip 预览与移除、天气添加城市对话框手填兜底与重名地区标签、文件解读复用扫描预算 + 预算耗尽提示 + DSH 未启用先冒泡、默认右键菜单对齐旧版模板（语音报时/节日提醒四项默认隐藏 + 工具区顺序）、快捷聊天工具活动提示与输入框显式 caret、天气城市子菜单空态提示与「删除城市」二级子菜单、会话右键菜单重命名/置顶/删除（DSH 投影可见提示）与待办面板非模态即时保存/行内编辑/徽标/空态；M4-T109：第八轮旧版差距 A1–A4（4.4.196）——提醒队列溢出裁决（64 上限/保高优先级/同优先级保新弃旧/overflow 计数+warning）、免打扰汇总走提醒队列 lifecycle（不绕过/不盖审批/真实交付结果）、自动自言自语避让提醒在屏、设置页抑制解除恢复（普通限时结束推进/存活重挂/挂起不推进）；M4-T108：第七轮旧版差距 7 项收尾（4.4.195）——应用图标（设置窗/对话框/主窗 `assets/icon.ico` + 启动 `QApplication::setWindowIcon`）、`QImageReader` 分配上限 1024 MB（只升不降）、启动前清 `QT_PLUGIN_PATH`/`QT_QPA_PLATFORM_PLUGIN_PATH`、每日一签免打扰（气泡进暂存/语音静音）、待办面板确定/取消 + 「下一条」摘要 + 编辑清触发戳（修保存永远丢失）、重要气泡占用期自言自语让路、点击台词语音门禁（暂停气泡倒计时+锁点击+80ms 轮询）、提醒队列免打扰门（普通提醒暂存、状态类穿透）、桌面通知 macOS 常显属性；M4-T107：第六轮旧版差距 4 项收尾（4.4.194）——聊天窗图片+9种文本附件混排（原文代码块进当前会话上下文，不再误转文件解读）、TTS 本地兜底每进程一次性说明气泡

- **角色动画**：直接解 `assets/characters/dafeiyu/videos/<分类>/*.webm`（VP9 + alpha，
  640×360 @24 fps），保留透明通道；默认按 0.72 缩放绘制（窗口 461×259，旧版键
  `scale` 0.1–4.0，右键「大小」/设置「桌宠大小」可调，缩放以底边中心锚定）。
  `facing=right` 时水平镜像（绘制与透明区命中同步镜像）。
  解码在后台线程（FFmpeg `libvpx-vp9`，单线程），GUI 线程按素材 fps × `playback_speed`
  （旧版键，0.1–8.0，默认 1.0；右键「播放速率」/设置「播放速率」）的间隔取帧。
- **交互**：
  - 左键只在角色不透明像素（alpha ≥ 16）上生效；透明区不响应；
  - 拖动（位移 ≥ 5px）= 移动窗口 + 播拖拽悬空动画，松开回待机并保存位置；
  - **拖拽物理**（`drag_physics`，默认关）：开时窗口以过阻尼弹簧跟随鼠标
    （k=200 / c=30，16 ms tick）并记录 0.15 s 轨迹；松手按 `throw_strength`
    （gentle 3600 / standard 4800 / strong 7200 / crazy 9000 px/s 软上限）
    估算初速，≥500 px/s 进入抛掷：重力 1400 px/s²、边界反弹（恢复 0.68）、
    地面摩擦 2.5/s、低速截止，落地静止后保存位置并回待机；低于死区原地放下；
  - 点击（未移动）= 随机播一条 `click/` 回应 + `assets/sounds/click.wav` 音效
    （winmm waveOut 按样本缩放 `click_sound_volume` 0–100，真正生效）；
    可开 `click_show_self_talk` 再弹头顶气泡（默认台词五句、时长 3.2s）；
  - **点击互动门禁**：点击回应未结束（动画没播完 或 气泡还在屏上）时再次点击忽略；
  - **Q 弹挤压**（R55，旧版 220ms squash）：点击回应时画面底中锚定先变矮变宽再恢复；
    弹弓发射/取消按拉拽进度回弹（中心锚定、bounds 内）；绘制与点击命中同步跟随挤压矩形；
- **待机行为链**（待机动画每播完一圈掷骰，概率与旧 Python 版一致）：
  30% 待机 / 10% 转向（`turn/` 播完才翻转朝向）/ 40% 随机动作（`random/` 一次性）/
  20% 自动走动（`move/`）。待机/转向按中线滞回带（可达界宽 × 7%）纠正朝向——
  朝向只跟随移动与转向，不由随机数翻转；`no_move` 跳过移动分支（概率并入动作）。
  走动：按屏幕可用区与角色 `body_box` 算身体可达界，按边缘可达性选方向，
  目标位移 [60, 240]px 且不越界；步幅取 `videos/move_strides.json`（缺省
  120px × 0.72 缩放）做整圈量化，位置由解码帧号与圈内逐帧位移曲线驱动
  （移动速度 = 步态速度，不打滑），到位保存位置。
- **自动自言自语**：`self_talk_enabled` 时按 [min, max] 秒随机排程（5–3600，
  max ≥ min），到点（可见、非点击/拖拽/抛掷中且门禁空闲）弹一条随机台词气泡，
  下次间隔追加气泡时长；配置重载/显示时重新排程，隐藏时停表。
- **设置页**（托盘或右键菜单「设置…」）：角色、点击音效开关/音量、点击自言自语、
  自动自言自语（开关/最小最大间隔/气泡时长/台词编辑，留空回退默认五句，单句
  截 120 字去重）、拖拽物理/甩出力度/禁止自动走动；保存原子写回
  `cpp-config.json` 并实时应用到主窗（窗口位置/朝向以主窗实时值为准，不被
  设置页打开期间的旧快照覆盖）；保存失败弹窗显式提示。
- **DSH 连接与对话（M2b-1）**：
  - 配置 `chat.dsh`（嵌套形状与旧 Python `config.json` 同形）：`enabled` /
    `base_url`（默认 `http://127.0.0.1:3001`，旧默认 `:3080` 自动迁移）/ `token` /
    `entry`（默认 `pet-ai`）；`chat.enabled` 为总开关。未启用时对话入口显式提示
    「还没连接 DSH：请先到「设置 → DSH 连接」打开「启用 DSH 原生后端」」，无本地模型回退。
  - `core/DshProtocol.*`（纯函数）：SSE 增量帧解析（`event:`/`data:` + 空行成帧、
    CRLF 容忍、注释丢弃、跨切片缓冲）、事件映射（`token` 正文增量 / `tool` 活动行 /
    `done` 回合结束 / `error` 显式失败）、历史投影（跳过 tool/空行、附件 `[图片 名]` 占位）、
    地址与入口归一化、HTTP 错误消息提取（优先插件 `{ok:false,error:{code,message}}`）。
  - `core/DshClient.*`（Qt Network 异步）：`POST /pet/v1/sessions` 解析并缓存入口会话
    （返回 sessionId / 标题 / 档名 / 角色卡名）；`POST /pet/v1/sessions/{id}/messages` 发
    最新一条用户文本（`client_msg_id` 幂等键）并消费 SSE；`GET .../messages` 拉历史；
    `cancelStream()` 主动停止（不算故障）；重复发送（JSON `{duplicate:true}`）按
    `streamFinished("duplicate")` 处理；无 `done` 断流、HTTP 错误、连接失败全部显式报错。
  - `ui/ChatWindow.*` 对话窗（托盘 / 右键菜单「打开对话…」）：标题栏显示连接状态与
    「档 · 角色 · 会话标题」，转写区呈现历史/用户消息/流式回复/工具活动行/错误提示，
    输入框 Enter 发送、忙时禁用并显示「停止」；打开即拉历史（正在回复时不覆盖）。
  - 设置页新增「DSH 连接」区：启用开关、地址、口令（密码框）、对话入口；保存归一化
    并实时更新客户端连接（改地址/口令会清空会话缓存）。
- **M2b-2（图片附件、文件解读、会话缺失自愈）**：
  - **聊天窗附件（M4-T107）**：可拖入图片或 9 种文本（txt/md/json/csv/py/log/yaml/yml/xml）、
    「附件…」按钮选择、Ctrl+V 粘贴剪贴板图片，合计 ≤10 个、图片单张 ≤10 MB / 总 ≤20 MB、
    文本合计 ≤20 万字符；显示「已附加：…」，发送时图片逐张上传 DSH 附件，文本读成
    ``附件：name（mime）```内容``` `` 代码块拼进当前会话请求正文（空输入+纯文本附件
    兜底「请分析这些附件。」），显示行附「附件：文件名」；重试保留原请求正文。
  - **文件解读**：拖文本类文件到桌宠主窗（或右键「解读文件」）→ `core/FileInterpret.*`
    有界读取并拼装「文件清单 + 代码块内容 + 解读指令」，固定发到 `pet-files` 入口（D126，插件
    单列「桌宠·文件识别」会话）；正文预算 18,000 字（插件 `MAX_TEXT` 20,000 的余量），超预算/读不出
    的文件显式提示未读取；`file_interpret.enabled` 开关（设置页 DSH 连接区）。
  - **会话缺失自愈**：发消息或拉历史遇到 404 /「会话不在 pet 映射中」时，走两段式
    `POST /pet/v1/admin/bindings {op:forget-session}`（自动带 confirmCode 重发）重置该入口会话映射，
    清缓存后重新解析并重试一次；仍失败才显式报错。
  - **真实插件对齐**：真实插件 `POST /pet/v1/sessions` 的 `slot` 是 id 字符串（不是对象），
    档名改由 `GET /pet/v1/sessions` 总览补查；按入口分别缓存标题/档名/角色卡名，
    切换入口（pet-ai ↔ pet-files）时标题栏随之切换。
- **语音朗读基础（M3a）**：
  - **文本清洗与切句** `core/SpeechText.*`：移植旧 Python `chat_reply_voice.py` 口径——
    `stripActions`（全角/半角括号舞台指示、嵌套逐层剥、不配对保留、行内代码里的括号不算、
    括号后接英文补空格）、`cleanForSpeech`（代码块→「代码略」占位、去图片、链接留文字、
    去标题/引用/列表/表格分隔线与强调记号、去尖括号标签）、`splitSentences`（按句末标点切句、
    单句上限 80 字按就近标点软切或硬切、纯标点碎片丢弃）；整条都是动作时拆不出句子不出声。
  - **DSH 语音合成客户端** `core/DshTts.*`（Qt Network 异步）：`POST /pet/v1/tts`
    `{text, entry?, session_id?}` + 请求头 `x-pet-strips-actions: 1` / `authorization`；
    响应 `{url, key, ring, ringName, cached, ms}` → `GET {base}{url}` 下载音频，
    `key` 匹配 `^[0-9a-f]{8,64}$` 时缓存为 `<dataDir>/tts-cache/dsh-<key>.mp3`（同键已有完整
    文件直接复用不再下载）；音频准入（≥256 字节且 MP3/WAV 魔数）不过关一律显式失败。
    结论三分：403 `tts-disabled` → Refused（停链只出文字）；422 `tts-nothing-to-speak` →
    NothingToSpeak（没有可念的话，不算失败）；其余（连不上/超时/502 重试耗尽/音频不可播）→
    Failed（带 `fallbackCategory` 归类，可回退本地引擎）。
  - **音频解码与播放**：`core/AudioClip.*` 用已随包链接的 FFmpeg（libavformat/avcodec/
    libswresample）把 mp3/wav 整段解码为 16-bit PCM（单句几毫秒；>180 秒拒绝）；
    `platform/AudioOut.*` 用 winmm `waveOut` 独立设备异步播放（25ms 轮询 `WHDR_DONE` 判完、
    按样本缩放音量）；不引入 QtMultimedia（避免第二套 FFmpeg 冲突）。
  - **语音通道** `core/VoiceChannel.*`：进程内唯一朗读出口，一次一句（Idle → Synthesizing →
    Playing）；忙时 `speak()` 返回 false（由调用方排队重试）；结论码与失败分别发 `speechRefused`
    / `speechSkipped` / `speechFailed` / `speechFinished`；合成 45 秒、播放（时长+8 秒）看门狗
    强制收口；`stop()` 取消在飞合成并停播（不发 finished）；`setFallbackSynth()` 兜底钩子
    （M3b-2 起由 `AppController` 注入本地 edge 兜底：DSH 未启用或合成失败时自动改用本地 edge 语音）。
  - **回复朗读** `core/ReplySpeechReader.*`：AI 回复流式结束后按句拆开，通道空闲时每 250ms
    滴灌下一句（单句随带会话 id / 入口名归属，插件按所属档的 TTS 链与音色念）；新回复替换
    尚未播出的同源排队句、不打断正在播的那句；`chat_reply_voice_enabled` 为热开关（默认关）。
  - **接线与 duck**：`AppController` 累积流式 token，`completed` 且开关打开时喂给朗读器；
    失败/拒绝在对话窗追加提示；语音播放期间点击音效自动降到 30%（`PetWindow::setAudioDuck`），
    念完恢复；设置页新增「语音（TTS）」区：念出回复开关；配置新增 `chat_reply_voice_enabled`。
- **全局热键 / 语音输入 / 手动朗读（M3b-1）**：
  - **全局快捷键** `core/HotkeySpec.*`：文本口径 `Ctrl+Alt+P`（修饰键顺序固定 Ctrl/Alt/Shift/Win；命名键/小键盘/F1..F24 裸键例外；裸字母与无主键/非 ASCII 拒绝；`fromKeyEvent` 供设置页录制）。
    `platform/RawInputHotkeys.*`：隐藏消息窗类 `lpfnWndProc` 注册后不变、按 `hwnd` 全局表派发；`RIDEV_INPUTSINK` Raw Input 主通道（自动重复过滤、250ms 去重），不可用时自动回退 `RegisterHotKey` + `WH_KEYBOARD_LL`；五个动作（看看屏幕/截图提问 M3c-2 起接本地 OCR + DSH 识屏；语音三件套已接）；重装热键 100 次无崩溃。
  - **语音输入** `core/VoiceInput.*`（WAV 封装 / 静音判定（≥100ms 且峰值 ≥200）/ idle→recording→pending→sending 状态机）+ `platform/AudioIn.*`（winmm `waveIn` 16k 单声道 s16，4×100ms 缓冲 + 30ms 轮询，失败显式）。
    热键录音开关空闲时**连按两下**（600ms 防误触）才开录、录音中再按取消、到 60s 上限整段取消丢弃；发送键结束录音 → `POST /pet/v1/stt` 转写 → 发对话窗（失败保留录音待重试）；截图并发送在发送那刻截主屏 PNG 随消息（无录音只发截图）；录音/识别期间气泡 `holdAutoHide` 常驻；语音触发的回复完成时强制朗读。
  - **手动朗读/音量**：对话窗「朗读」「停止朗读」按钮（朗读最近一条 AI 回复，`ReplySpeechReader::speakNow` 无视自动朗读开关）；`chat_reply_voice_volume`（0–100 默认 100）+ `VoiceChannel::setVolume`；设置页「语音（TTS）」区音量与「全局快捷键」区（录制/清除）。
- **本地 edge 兜底（M3b-2）**：
  - **合成客户端** `core/EdgeTts.*`（Qt WebSockets 直连 `wss://speech.platform.bing.com/consumer/speech/synthesize/readaloud/edge/v1`）：
    `Sec-MS-GEC` v2 令牌（300 秒时间桶 + 改造 SHA-256 + CS64，与 edge_tts 7.3.1 逐字对齐）；请求头
    `Origin`/`User-Agent`/`Cookie: muid=…` 等；文本帧 `speech.config`（`audio-24khz-48kbitrate-mono-mp3`）+
    `ssml`（XML 转义、长文本按 4096 字节分片逐片合成）；接收按 `turn.end` 收口、二进制帧按 2 字节大端头长
    解头（`Path:audio` + `Content-Type: audio/mpeg`）；`setProxy(NoProxy)` 强制直连绕系统代理。
  - **重试 / 回落 / 缓存**：单次尝试 12 秒看门狗，失败重试 2 次（1.5 秒间隔）后回落默认音色
    `zh-CN-XiaoxiaoNeural`（最多 6 次尝试）；成功写 `<dataDir>/tts-cache/edge-<sha256(voice|rate|pitch|text)>.mp3`
    （≥256 字节才算命中）；403/422 等 `VoiceChannel` 结论照旧（Refused / NothingToSpeak 不走兜底）。
  - **接线与设置**：`AppController` 创建 `EdgeTts` 并注入 `VoiceChannel::setFallbackSynth()`（结果异步回传，
    避免在失败处理栈内重入播放；退出时取消在飞合成；改设置热更新）；`Config` 新增
    `edgeTtsVoice`/`edgeTtsRate`/`edgeTtsPitch`（键 `voice_chime_voice`/`voice_chime_rate`/`voice_chime_pitch`，
    语速 -100..100、音调 -50..50 夹取）；设置页语音区新增「本地兜底音色」（36 项静态表）与「兜底语速 / 音调」。
- **主动播报与唤醒（M3c-1）**：
  - **语音报时** `core/Chime.*`：对齐旧 Python `pet/voice_chime.py`——六种节奏 `hourly` / `every_30` / `every_15` /
    `every_5` / `every_minute` / `custom`；`isChimeMinute` / `nextChimeInSeconds` / `chimeSlot`（`YYYY-MM-DDTHH:MM#模式`）/
    `chimeIndexInDay`；中文口播（「现在是上午九点整」/「现在上午九点05分」）与阿拉伯数字气泡（「现在下午 15:45」）；
    台词库中文 120 条 / 英文 96 条（按音色 `zh` 前缀选库，自定义非空整体替换），64 位 LCG + Fisher–Yates 按日期确定性洗牌
    （同日跨进程一致）；气泡 8000 ms；配置清洗（时间点 / 台词 120 字去重 / 音量 0..100 / 语速 −100..100 / 音调 −50..50），
    音色/语速/音调沿用 `edgeTts*`（空音色回落 `zh-CN-XiaoxiaoNeural`）。
  - **节日提醒** `core/Festival.*` + `core/FestivalCalendar.*` + `core/FestivalTables.h`：46 项（中国 14 + 24 节气 + 西方 8；
    清明 id `qingming` 名「清明节」同时带 `solar_term` 与 `cn` 类别；西方为情人节/愚人节/复活节/母亲节/父亲节/万圣节/平安夜/圣诞节，
    不含感恩节、小年）；农历/节气用 `lunar-python` 一次性生成 1900–2100 查表（春节表 + 农历年信息位表 + 24 节气日表，
    运行期零依赖）；复活节 Anonymous Gregorian、母亲节/父亲节 `nthWeekday`；命中排序 中国节日 → 节气 → 西方节日 → 同类按名字；
    提醒时间 `times` 模式 1..6 次在 09:00–21:00 均分、`custom` 模式自定义时间点（空回落 09:00）；文案池 中国/节气 `QUOTES_CN`、
    西方公有领域 + 电影 + 游戏 + 歌曲、自定义追加；`buildFestivalText`「今天是X、Y。文案」；槽位 `YYYY-MM-DDTHH:MM` 与
    启动补提醒 `YYYY-MM-DD#startup`（已过首个提醒点才补）；无节日手动文案「今天没有特别的节日或节气。」。
  - **每日一签** `core/Divination.*`：48 支签（签号 = 下标 + 1 只增）、档位 `上上/上/中平/下` 权重 4/18/56/22；
    `splitmix64` 种子 = `_splitmix64(toordinal × 0x2545F4914F6CDD1D)`；同一天必得同一支、一轮 48 天不重复、走满清空重开；
    状态 `{date, quote_id, hint_date, drawn[]}` 清洗落盘；气泡两行〔档〕签题 + 解签，详版签头 + 四句 + `解签：…`，
    播报「今日X签，签题。签文：…。解签：…」；「抽签中...」等待文案；点击提示一天一次。
  - **调度与接线** `core/ProactiveScheduler.*`：20 秒 tick 驱动报时/节日（槽位去重，同一分钟只播一次；同分钟节日要语音时
    报时让位；节日启动补提醒并盖戳本分钟槽位不双播）；每日一签当天锁定、先冒/念「抽签中...」→ 等通道空闲（150 ms 轮询、
    6 s 上限）→ 静 2.8 s 揭签（气泡 card_lines + 按 `divination_speak` 播报），揭签期间重入拒绝；语音通道忙时只留最新一条待播
    （覆盖旧请求）每 500 ms 重试，不叠音；手动入口 `sayChimeNow` / `remindFestivalNow` / `drawDivinationNow`（右键与托盘
    「报时一下 / 今日节日 / 抽支签」；报时/节日无视总开关，抽签受 `divination_enabled` 门控）。
  - **主动唤醒取件（R26）**：`DshClient::claimProactive()` `POST /pet/v1/proactive/claim` body `{}` →
    `{ok, enabled, items:[{id,text,createdAt,entry,slotId}]}`（空 text 丢弃，错误显式 `proactiveClaimed(false,…)`）；
    插件 `enabled=true`（有桌宠对话开着主动唤醒）5 秒快轮询、否则 60 秒慢轮询，失败指数退避 ×2 封顶 ×20、成功归 1；
    `AppController::onProactiveItems` 冒气泡 8000 ms + 按「念出回复」投喂 `ReplySpeechReader`（聊天窗不动，红线 6）；
    取件开关 = DSH 启用 ∧ 对话启用。
  - **配置 / 设置页**：`Config` 新增旧 Python 同名平铺键 `voice_chime_*`（8 项）、`festival_reminder_*`（10 项）、
    `festival_custom_quotes_cn/west`、`divination_enabled/speak/hint/state`（缺省默认 / 脏值忽略 / 越界夹取）；
    设置页新增「主动播报（报时 / 节日 / 抽签）」分组（报时节奏+开关、自定义时间点、弹气泡/附台词、节日开关+语音播报、
    提醒范围中国/节气/西方/附文案、提醒方式 times/custom + 次数 + 时间点联动启用、每日一签+点击提示+抽签朗读联动启用）；
    抽签状态变更经 `divinationStateChanged` 实时写回 `cpp-config.json`。
- **本地 OCR 与识屏（M3c-2）**：
  - **本地 OCR** `core/OcrService.*`：进程内 ONNXRuntime C++ 1.32.0（CPU-only）加载
    `resources/rapidocr_models` 的 `PP-OCRv6_det_small.onnx` / `ch_ppocr_mobile_v2.0_cls_mobile.onnx` /
    `PP-OCRv6_rec_small.onnx`；逐项复刻 RapidOCR 0.x 管线（缩放边界 2000/30、竖向补边、Det 限长 736
    双线性 + `(v/255−0.5)/0.5` BGR→NCHW、DB 后处理：阈值 0.3 → 2×2 膨胀 → 8 邻接连通域 → 凸包 +
    旋转卡壳最小外接矩形 → box_score ≥0.5 → unclip 1.6 → 缩回原图 → sorted_boxes 按 y 分行行内按 x、
    透视裁剪 `quadToQuad` + 双线性、高/宽 ≥1.5 逆时针 90°、Cls 192×48 >0.9 判 180° 翻转、Rec CTC
    贪心解码且字符表 18710 项内嵌在 rec 元数据）；`score < 0.5` 或空文本丢弃；不引入 OpenCV/NumPy/Python。
  - **文本后处理** `ocr::readingLines` / `readingOrder` / `joinInline` / `renderText`：与旧 Python
    `pet/screen_capture/ocr.py` 同口径（按 top 排序、竖向重叠 > 0.5×min(行高,块高) 归同一行、行内按
    left、行按 `(span_top, min_left)`；CJK 相邻不插空格其余单空格；行间 `\n` 丢空行）。
  - **模型目录** `ocr::resolveModelDir` / `modelProblem`：显式目录 > `DSH_PET_OCR_MODEL_DIR` >
    可执行文件旁 `resources/rapidocr_models` > 向上 8 级 > 当前目录；缺文件人话提示「缺少本地 OCR
    模型文件 … 请重新安装」；`OcrService::probe()` 可加载三模型并返回字符表项数（自检用）。
  - **识别接口**：`recognize(image, cpuThreads=2)` 同步；`recognizeAsync(image)` 走内部单线程池
    （正忙/空图/关停返回 false，结果 `recognized(pet::OcrResult)` 队列回对象线程）；每次识别在栈上
    构造并析构 `OcrEngine`（`DisableCpuMemArena()`、1–2 线程、关自旋），内存尽力归还但进程内不保证
    归零（见已知限制）；退出时 `shutdown()`。
  - **看看屏幕（`pet-screen`）/ 截图提问（`pet-shot`）**：热键 `look_screen` / `screen_capture`、
    右键菜单与托盘「看看屏幕」「截图提问」→ 截主屏（`grabWindow(0)`）→ 气泡「让我看看…」/「让我看看这张图…」
    （6000 ms）→ 本地 OCR → 附 `screenshot.png` 图片附件 + OCR 文本发 DSH → 成功气泡
    `max(4000, min(12000, 字数×150))` 并按「念出回复」投喂 `ReplySpeechReader`（不进对话窗，红线 6）；
    提示词对齐旧 Python `pet/vision.py`（前台应用「进程名 | 标题」元数据、回应要求、OCR 附注、含角色名的身份提示）。
  - **显式失败与门控**：DSH 未启用提示先到设置页启用；上一张未看完「上一张还没看完呢…」（3200 ms）；
    4 秒限流「喘口气嘛，刚看过啦…」（3200 ms）；截屏/编码/OCR 失败、空回复、非 completed、流失败
    统一「看不清啊…」+ 原因气泡并记日志。
- **气泡**：`SpeechBubble`（圆角白底 + 小尾巴，自动换行、贴屏内、跟随桌宠），
  自带 `holdAutoHide()` / `releaseAutoHide()` 暂停/恢复自动隐藏剩余倒计时——
  4.4.83 的「语音生成/朗读期间气泡不先消失」机制保留，M3 语音直接接。
- **配置**：`<dataDir>/cpp-config.json` 新增 `drag_physics`、`throw_strength`、
  `no_move`、`self_talk_min_interval`、`self_talk_max_interval`、`facing`
  （键名与旧 Python `config.json` 一致，便于最后切换导入；脏值回退默认/越界夹取）；
  M2b 起 `chat` / `chat.dsh` / `file_interpret` 也按旧版嵌套形状落盘。
- **日志**：`<dataDir>/pet-cpp-<pid>.log`；单实例：`<dataDir>/instance.lock`。
- `--self-test`：离屏自检 **112 项**（4.5.4 起，以 `verify_all.py` 实跑输出为准；下列为 M3c-2 落地时 91 项的基础清单，此后各里程碑续增）：配置/行为字段、DSH 配置与旧端口迁移、SSE 帧/事件映射/历史投影/错误提取、文件解读拼装与图片附件限制、对话窗、语音文本清洗/切句、TTS 音频准入与失败归类、FFmpeg 解码 WAV→PCM、回复朗读器滴灌、语音通道未连接显式失败、快捷键文本口径/录制转换、语音输入 WAV/静音/状态机、本地 edge 令牌/SSML/默认配置/缓存键、农历查表（春节/闰六月/清明）、报时文本与台词、报时调度槽位与自定义时间点、节日命中排序/文案/提醒时间与槽位、每日一签确定性向量、主动播报默认配置、本地 OCR 模型目录/3 个模型文件/`probe` 加载与字符表 18710 项/阅读行与拼接/识屏提示词、素材索引与步幅、首帧解码/alpha、
  窗口 flags/尺寸、气泡显示/暂停/恢复、物理初速/抛掷静止、移动可达界/量化/曲线进度、
  自言自语排程、托盘图标、日志），退出码 0/1。
- 单元测试（Qt Test，十二个可执行；合计 **317 passed / 4 skipped**，以 `verify_all.py` 实跑为准——下列各套数字为落地当时值）：
  - `pet_cpp_tests`：**35 passed / 1 skipped**（含 init/cleanup；M2a：行为配置/移动/物理/主窗动作链/拖拽物理/设置页；
    DSH 协议/配置/假服务器端到端 SSE 与错误路径/对话窗/设置页 DSH 字段/图片附件/会话自愈/文件解读；
    另有 `PET_CPP_DSH_URL` 门控的真实 DSH 联调用例：默认跳过，设 `PET_CPP_DSH_SEND` 才真的发消息）。
  - `pet_cpp_voice_tests`（M3a 新增）：**8 passed / 1 skipped**——SpeechText 清洗与切句、WAV→PCM 解码、
    `DshTts` 假服务器与结论分支（音频/本地缓存复用/403/422/502/坏音频）、`VoiceChannel` 全链路与
    失败/拒绝/解码失败/未连接/兜底钩子、`ReplySpeechReader` 滴灌/替换/停止、`chat_reply_voice_enabled` 配置；
    另有 `PET_CPP_DSH_URL` 门控的真实 TTS 合成+解码用例（真实 DSH 实测：环 breeze / 24kHz 单声道 / 2.2 秒）。
  - `pet_cpp_m3b_tests`（M3b-1 新增）：**12 passed / 1 skipped**（默认）——HotkeySpec 解析/归一/录制转换、WAV 封装/静音判定/状态机、Config 音量与热键往返、对话窗手动朗读按钮、设置页音量/热键、RawInputHotkeys 应用/派发/自动重复/重装 100 次/非法项/清空、旧通道回退、DshClient 假服务器 STT 成功与 403、`speakNow` 绕过自动开关、AudioIn 真实设备录音或显式失败；`PET_CPP_DSH_URL` 门控真实 STT 用例（本机 13 passed，日志「真实 DSH STT：转写=。」）。
  - `pet_cpp_m3b2_tests`（M3b-2 新增）：**11 passed / 1 skipped**（默认）——Sec-MS-GEC v2 令牌（4 组 Python 向量 + 300 秒分桶）、文本清洗/SSML 切分/语速音调/音色归一/请求帧/缓存键、配置与设置页往返、假 WebSocket 服务端端到端合成与缓存命中、重试并回落默认音色、显式失败与取消、长文本分片、`VoiceChannel` 走本地 edge 兜底、403/422 不兜底；`PET_CPP_EDGE_LIVE=1` 门控真实 edge 合成用例（本机 12 passed，日志「真实 edge TTS：音色=zh-CN-XiaoxiaoNeural 时长=2304ms 采样率=24000 尝试=1」）。
  - `pet_cpp_m3c1_tests`（M3c-1 新增）：**13 passed / 0 skipped**（11 用例 + init/cleanup）——报时文本/六种节奏/槽位/自定义时间点与台词清洗/确定性洗牌向量/中英文与自定义台词、农历查表与 2026 全年 24 节气、46 项节日 id 快照/多命中排序/文案池/提醒时间 1..6 次与槽位、48 支签向量/档位概率/排除已抽/48 天一轮不重复/状态清洗/气泡与播报文本、配置默认与脏值夹取/ConfigStore 往返、设置页回读与抽签状态保留、假 HTTP 服务器 `claimProactive`、调度报时槽位去重/节日语音让位/启动补提醒不双播/手动入口、抽签提示与等待→揭签流程/当天锁定/跨天新签、主动唤醒慢/快轮询与退避封顶、真实 `VoiceChannel` + 假 TTS 服务器集成（报时念出、通道忙待播覆盖、主动唤醒消息经 `ReplySpeechReader` 受开关控制）。
  - `pet_cpp_m3c2_tests`（M3c-2 新增）：**11 passed / 0 skipped**——阅读行分组与行内排序/`joinInline` CJK 拼接/`renderText`、模型解析（3 文件/环境变量/自动探测/显式优先/缺件人话文案）、提示词构建、错误路径（缺模型/空图/异步拒绝）、`probe` 字符表 18710 项、真实整图 OCR（`tests/data/ocr_sample.png`：识别出「你好世界 鲸鱼娘 / 今天天气不错 Hello OCR」）、白图无文字、异步识别信号与并发拒绝、假 DSH 服务器 `pet-screen` 附件上传 + 消息 SSE 端到端。

### 数据目录（与旧 Python 版完全分开）

- Windows：`%APPDATA%\dsh-pet-desktop-cpp`（旧 Python 版是 `%APPDATA%\dsh-pet-standalone`）
- 其它平台：`QStandardPaths::AppDataLocation`（org `PangBai-x`、app `dsh-pet-desktop-cpp`）
- 可用 `--data-dir <dir>` 或环境变量 `DSH_PET_CPP_DATA_DIR` 覆盖。

素材目录解析顺序：`--assets-dir` > `DSH_PET_CPP_ASSETS` > 可执行文件旁 `assets/`
> 从可执行文件目录向上逐级找含 `characters/dafeiyu/videos/manifest.json` 的 `assets/`。
开发期直接复用仓根 `assets/`（只读），不复制素材。

## 环境要求（已在本机实测）

| 组件 | 版本 / 路径 |
|---|---|
| Visual Studio | Community 2026 18.13，Native Desktop 工作负载、MSVC 14.52（v145）、Windows SDK 10.0.26100 |
| CMake / Ninja | `D:\IDEA\Visual Studio\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`（4.3.1）、`...\Ninja\ninja.exe`（1.13.2） |
| Qt | **6.12.1 LTS**，`F:\Qt\6.12.1\msvc2022_64`（模块：qtbase、qtsvg、qttools、qtmultimedia、qtwebsockets、qtimageformats） |
| FFmpeg | **8.1 LGPL shared**，`F:\ffmpeg\8.1\lgpl-shared`（BtbN `ffmpeg-n8.1-latest-win64-lgpl-shared-8.1.zip`，含 `libvpx-vp9`） |
| ONNXRuntime | **1.32.0** CPU-only C++ 开发包，`F:\onnxruntime\1.32.0`（NuGet `microsoft.ml.onnxruntime.1.32.0.nupkg`；`include/`、`lib/onnxruntime.lib`、`bin/`） |

Qt 安装说明：`aqtinstall 3.3.0` 尚不认识 Qt 6.12 的仓库新布局（会找
`qt6_6121/qt6_6121/Updates.xml`，实际是 `qt6_6121/qt6_6121_msvc2022_64/Updates.xml`），
本次是按 Qt 在线仓库 `Updates.xml` 的归档直下 + 解压到 `F:\Qt\6.12.1\msvc2022_64`。
Qt 6.12 LTS 与项目 AGPL-3.0-or-later 兼容，按 **LGPLv3 动态链接**使用。`windeployqt`
与 aqt 解压的安装前缀都**不带**许可文本，所以 LGPLv3 / GPLv3 全文入仓在
`cpp/packaging/Qt-LICENSE-*.txt`，打包时随包（`THIRD_PARTY_NOTICES.md` 第 11 节）。

### FFmpeg 开发包（M1 新增，解动画透明通道必需）

- **为什么要它**：角色 webm 的透明通道是 VP9 alpha。QtMultimedia 的
  `QMediaPlayer`/`QVideoSink` 实测会丢 alpha（角落像素 alpha=1、黑底），且 Qt 自带的
  精简 `avcodec-63.dll` 不含 libvpx。FFmpeg 的 `libvpx-vp9` 解码器能完整保留 alpha。
- **来源**：
  `https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/latest/ffmpeg-n8.1-latest-win64-lgpl-shared-8.1.zip`
  （约 78 MB，解压到 `F:\ffmpeg\8.1\lgpl-shared`，保留 `bin/ include/ lib/`）。
- **验证**：`F:\ffmpeg\8.1\lgpl-shared\bin\ffmpeg.exe -hide_banner -decoders | findstr libvpx-vp9`
  应输出 `libvpx-vp9`（本机 `libvpx v1.17.0`）。
- **CMake 定位**：`-DPET_FFMPEG_ROOT=<路径>` > 环境变量 `FFMPEG_ROOT` > 默认
  **先探测 `F:/ffmpeg/8.1/trimmed-shared`（M4-T9-2 裁剪版，推荐）→ 回退 `F:/ffmpeg/8.1/lgpl-shared`（完整版）**
  （两者都不存在则配置阶段直接报错提示）。
- **裁剪构建（M4-T9-2，默认形态）**：完整 lgpl-shared 五件套 ~126 MB 里本仓只用到
  matroska demux + libvpx_vp9 解码（原生 vp9 丢 alpha）+ mp3/wav + swscale/swresample。
  用 MSYS2 UCRT64 工具链（winget 装 MSYS2 + `pacman -S make nasm
  mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-libvpx pkg-config diffutils`）跑
  `--disable-everything` 白名单构建（demuxer=matroska,wav,mp3 / decoder=libvpx_vp9,vp9,
  mp3float,PCM 族 / parser=vp9,mpegaudio / protocol=file，其余全禁），**五件套 126 → 约 7 MB**
  （avcodec 89.9 → 1.57）。构建脚本与流程：`F:/ffmpeg/8.1/trimmed-src/build.sh`（约 3 分钟），
  产物 `F:/ffmpeg/8.1/trimmed-shared`；运行库多两个：`libvpx-1.dll`（1.3 MB）与
  `libwinpthread-1.dll`（0.1 MB，libvpx 依赖），依赖经 `dumpbin /DEPENDENTS` 审计仅
  KERNEL32 + UCRT（Win10+ 自带）。**改白名单后重建约 3 分钟**；许可 LGPL-2.1-or-later
  （`FFmpeg-COPYING.LGPLv2.1` 随包），打包脚本按根目录自动选择许可文件。
- **随包运行库**：裁剪版 7 个 DLL（五件套 + libvpx-1 + libwinpthread-1，约 8 MB）；完整版
  5 个 DLL（约 126 MB）。部署目录当前约 **140.9 MB**（Qt ~30 + FFmpeg ~8 + ONNXRuntime ~20.6
  + OCR 模型 31 + 核心素材 50）。
- **许可**：完整版构建启用了 `--enable-version3`，属 **LGPL-3.0-or-later**；裁剪版为
  **LGPL-2.1-or-later**。动态链接使用，与项目 AGPL-3.0-or-later 兼容。部署/打包时须随包携带
  `FFmpeg-LICENSE.txt`（完整版取 `F:\ffmpeg\8.1\lgpl-shared\LICENSE.txt`，裁剪版取
  `FFmpeg-COPYING.LGPLv2.1`，打包脚本自动选择）与 `THIRD_PARTY_NOTICES.md` 第 9 节
  （裁剪版多带的 `libvpx-1.dll` / `libwinpthread-1.dll` 许可全文也在该节）。

### ONNXRuntime 开发包（M3c-2 新增，本地 OCR 推理必需）

- **为什么要它**：C++ 版本地 OCR 要纯进程内推理、不依赖 Python；`OcrService` 直接链接
  ONNXRuntime C++ API（MIT），与旧 Python 版同一推理引擎、同一套随包 ONNX 模型。
- **来源**：NuGet `https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime/1.32.0/microsoft.ml.onnxruntime.1.32.0.nupkg`
  （184,391,411 字节；解压出 `build/native/include/*.h`、`runtimes/win-x64/native/onnxruntime.dll`、
  `onnxruntime.lib`、`onnxruntime_providers_shared.dll`、`LICENSE`、`ThirdPartyNotices.txt`）。
  GitHub Release 的 `onnxruntime-win-x64-1.32.0.zip` 本机直连/代理都只有 ~10 KB/s，故改走 NuGet（~32 MB/s）。
  已解压到 `F:/onnxruntime/1.32.0/{include,lib,bin}`（原始包解压目录 `F:/onnxruntime/extract/` 保留
  `LICENSE` / `ThirdPartyNotices.txt`）。
- **CMake 定位**：`-DPET_ONNXRUNTIME_ROOT=<路径>` > 环境变量 `ONNXRUNTIME_ROOT` > 默认
  `F:/onnxruntime/1.32.0`（不存在则配置阶段直接报错提示）。CMake 链接 `onnxruntime.lib`，并把
  `onnxruntime.dll`、`onnxruntime_providers_shared.dll` 拷到可执行文件旁（含全部测试目标）。
- **随包运行库与许可**：两个 DLL 共约 20.6 MB；部署目录另随 `ONNXRuntime-LICENSE.txt`（MIT 全文）与
  `ONNXRuntime-ThirdPartyNotices.txt`（包内第三方声明原文），见 `THIRD_PARTY_NOTICES.md` 第 10 节。

## 构建与测试

```powershell
$cmake = "D:\IDEA\Visual Studio\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
cd F:\code\鲸鱼娘\vendor\dsh-pet-indesktop\cpp

# 配置（VS 2026 生成器自动定位 MSVC/SDK；FFmpeg 默认 F:/ffmpeg/8.1/lgpl-shared，
# ONNXRuntime 默认 F:/onnxruntime/1.32.0，也可 -DPET_ONNXRUNTIME_ROOT=<路径> 或设 ONNXRUNTIME_ROOT）
& $cmake -S . -B build -G "Visual Studio 18 2026" -A x64 `
  -DCMAKE_PREFIX_PATH=F:/Qt/6.12.1/msvc2022_64 -DBUILD_TESTING=ON

# 编译（POST_BUILD 自动把 5 个 FFmpeg DLL + 2 个 ONNXRuntime DLL 拷到 Release 目录）
& $cmake --build build --config Release --parallel

# 单测（QtTest 直接在控制台打印在 Windows 不稳定，建议 -o 写文件看结果）
$env:QT_QPA_PLATFORM = "offscreen"
$env:PATH = "F:\Qt\6.12.1\msvc2022_64\bin;$env:PATH"
.\build\Release\pet_cpp_tests.exe -o "$env:TEMP\petcpp_test.txt,txt"
Get-Content "$env:TEMP\petcpp_test.txt"

# 自检（离屏）
.\build\Release\dsh-pet-desktop-cpp.exe --self-test
# 正常运行（真实桌面）
.\build\Release\dsh-pet-desktop-cpp.exe
```

**全量验证一键脚本（4.5.3 / M4-T145 起）**：构建 + 12 套 QtTest + 自检，已做并行化：

```powershell
# 增量构建 + 全量测试 + 自检（16 核实测约 17s）
python cpp/scripts/verify_all.py
# clean 全量重建 + 全量测试 + 自检（最坏情况，实测约 95s）
python cpp/scripts/verify_all.py --clean
```

加速点：MSVC `/MP` 源文件级并行 + `pet_cpp_core` 预编译头（Qt/STL 头只解析一次）+ `cmake --build --parallel`（MSBuild 工程级并行），clean 全量构建由约 218s 降到约 78s；测试阶段把 `pet_cpp_tests`（M3c 时期 183 个函数整跑约 76–87s；当前 187 个）按 `-functions` 轮转拆 16 组并行、其余 11 套同时跑（全套约 15s）；`--self-test` 约 1s（4.5.4 起自检复用单一主窗实例，2.4s → 0.93s）。可选参数 `--skip-build` / `--skip-selftest` / `--jobs N` / `--clean` / `--cmake <路径>`（或 `PET_CMAKE`；默认读 CMakeCache 的 `CMAKE_COMMAND`）。自检默认打印相邻检查之间 ≥100ms 的慢点与总耗时（`PET_SELFTEST_TIMING=0` 可关闭）。脚本自动解析 CMakeCache 中的 Qt `bin` 并设置 `QT_QPA_PLATFORM=offscreen`，无需手动配 PATH。

部署（M4-T9-1 起推荐一条龙脚本 `python cpp/scripts/package_windows.py`，见下文「Windows 打包一条龙」；
手动组装参考，部署目录约 **140.9 MB**，含 Qt6Network/Qt6WebSockets + 裁剪 FFmpeg + ONNXRuntime + OCR 模型 + 核心素材）：

```powershell
$env:PATH = "F:\Qt\6.12.1\msvc2022_64\bin;$env:PATH"
windeployqt --release --no-translations --no-system-d3d-compiler --no-opengl-sw `
  --dir build\deploy build\Release\dsh-pet-desktop-cpp.exe
Copy-Item build\Release\dsh-pet-desktop-cpp.exe build\deploy\
Copy-Item build\Release\avcodec-62.dll, build\Release\avformat-62.dll, `
  build\Release\avutil-60.dll, build\Release\swscale-9.dll, `
  build\Release\swresample-6.dll build\deploy\
Copy-Item build\Release\onnxruntime.dll, build\Release\onnxruntime_providers_shared.dll build\deploy\
Copy-Item F:\ffmpeg\8.1\lgpl-shared\LICENSE.txt build\deploy\FFmpeg-LICENSE.txt
Copy-Item F:\onnxruntime\extract\LICENSE build\deploy\ONNXRuntime-LICENSE.txt
Copy-Item F:\onnxruntime\extract\ThirdPartyNotices.txt build\deploy\ONNXRuntime-ThirdPartyNotices.txt
```

**模型目录**：开发期 `resolveModelDir` 从可执行文件向上 3 级找到仓库 `resources/rapidocr_models`；
打包（M4-T9-1）起模型随包放到 exe 旁 `resources/rapidocr_models`（含 `SHA256SUMS`），安装版不再依赖回退。

**Windows 打包一条龙（M4-T9-1）**：

```bash
/f/code/鲸鱼娘/.venv/Scripts/python.exe cpp/scripts/package_windows.py
# 可选：--skip-installer 只组装部署目录；--qt-bin / --iscc / --ffmpeg-root / --onnx-license-dir 覆盖默认路径
```

流程：windeployqt → 主程序 + FFmpeg / ONNXRuntime DLL → 许可随包（FFmpeg / ONNXRuntime /
`THIRD_PARTY_NOTICES.md`，以及仓根 `LICENSE` → `LICENSE.txt`、`NOTICE`、`Qt-LICENSE-LGPLv3.txt`、
`Qt-LICENSE-GPLv3.txt`——`step_project_notices`，缺任一即中止；M4-T160）→ 模型随包 + `SHA256SUMS` 生成并逐行复核 → 部署真实平台 `--self-test`（要求 exit 0，当前 112 PASS）→ ISCC 编译 `cpp/packaging/dsh-pet-desktop-cpp.iss`（版本从 CMake 读取经 `/DMyAppVersion` 注入）→
`cpp/build/package/dsh-pet-desktop-cpp-<ver>-setup.exe`（T9-2 实测 0.13.0 = **92.1 MB**；R78 复打的 4.5.5 为 **115.5 MB** / 121,041,504 B——含素材与裁剪 FFmpeg，lzma2/max 约 45 s）。
安装包按用户安装（`{localappdata}\Programs\dsh-pet-desktop-cpp`，免管理员，AGPL License 页，`CloseApplications=no`
——RestartManager 查询在非交互/静默升级会卡死），与旧 Python 版目录互不覆盖。
**素材随包**：`pet.catalog.CHARACTERS`（dafeiyu）的 videos 核心六类 + manifest + `assets/sounds/` + `icon.ico`
；**frameseq（~1.5 GB）不随包，改由 R66 首跑自动供给（后台低优先级、每轮预算、`PET_FRAMESEQ=0` 可禁用）；events 已由 M4-T82 并入随机动作池**。
安装生命周期已实测：静默安装 7.8 s → 装位自检 99 PASS → 静默卸载清空。

**瘦身已完成（T9-2）**：FFmpeg 裁剪版五件套 126 → **约 7 MB**（部署 258.2 → 140.9 MB，安装包
127.6 → 92.1 MB）；三链回归全绿（webm alpha 走 libvpx-vp9 + 新 mp3 fixture + wav）；ONNXRuntime
19.6 MB 为官方 CPU-only 最小形态，暂不动。见上文「裁剪构建」。

**部署目录口径（2026-12-23 起）**：以后里程碑直接更新 `cpp/build/deploy`（覆盖 `dsh-pet-desktop-cpp.exe` 与新增 DLL），
不再新建 `deploy-m3bN` 副本；`build/deploy-m3b1` / `build/deploy-m3b2` 已删除。部署目录自检**不要**设
`QT_QPA_PLATFORM=offscreen`（部署目录无 `qoffscreen.dll`，会 exit 127），直接跑真实 Windows 平台。

注意：`windeployqt` 只带 `platforms/qwindows.dll`；离屏跑部署目录需另拷
`qoffscreen.dll`（且离屏插件没有字体目录，气泡中文会显示方块，仅测试环境现象），
真实桌面平台运行 `--self-test` 或直接启动都正常。M3b-2 起工程链接 `Qt6::WebSockets`，
部署/打包别漏 `Qt6WebSockets.dll`（`windeployqt` 会按 exe 依赖自动带，手工拷 DLL 时注意补上）。

## 目录结构

```
cpp/
├─ CMakeLists.txt          # 静态库 pet_cpp_core + 主程序（CMake 工程名 / 目标名 dsh_pet_desktop_cpp，产物 dsh-pet-desktop-cpp；M4-T160 前叫 whale_pet_cpp）+ 12 个测试可执行；源文件清单以本文件为准（src/ 共 348 个 .cpp/.h）
├─ src/
│  ├─ main.cpp             # 参数解析、日志、单实例、--self-test、进入事件循环
│  ├─ core/                # 与 UI 无关的基础设施（下列只列早期骨架，完整清单见 CMakeLists.txt）
│  │  ├─ Paths.*           # 数据目录 / 素材目录解析、平台描述
│  │  ├─ Config.*          # Config 结构 + 容错 JSON 读写（cpp-config.json）
│  │  ├─ Logging.*         # Qt 消息处理器 → 文件 + stderr
│  │  ├─ WebmClip.*        # FFmpeg(libvpx-vp9) 同步解码器，RGBA8888 保留 alpha
│  │  ├─ ClipPlayer.*      # 后台线程解码 + 有界队列 + GUI 定时取帧（循环/一次性）
│  │  ├─ CharacterLibrary.*# 角色素材索引（idle/click/drag/turn/move/random、manifest、move_strides）
│  │  ├─ Physics.*         # 拖拽弹簧 / 松手初速估算 / 抛掷积分与边界反弹（纯函数）
│  │  ├─ DshProtocol.*     # DSH /pet/v1 纯协议：SSE 帧解析/事件映射/历史投影/地址归一化
│  │  ├─ DshClient.*       # DSH HTTP+SSE 客户端（Qt Network）：会话解析/发消息/附件上传/历史/取消/缺失自愈
│  │  ├─ FileInterpret.*   # 文件解读：文本后缀白名单/有界读取/预算拼装/图片类型判定
│  │  ├─ SpeechText.*      # 语音文本：剥括号舞台指示 / markdown 清洗 / 切句（旧 Python 同口径）
│  │  ├─ HotkeySpec.*      # 全局快捷键文本口径（parse/canonical/normalize/fromKeyEvent）
│  │  ├─ VoiceInput.*      # 语音输入：WAV 封装 / 静音判定 / 录音发送状态机
│  │  ├─ DshTts.*          # DSH 语音合成：POST /pet/v1/tts + 下载音频 + 本地缓存 + 结论三分
│  │  ├─ EdgeTts.*         # 本地 edge 语音兜底：WebSocket 直连 + Sec-MS-GEC v2 + SSML + 重试/回落/缓存
│  │  ├─ AudioClip.*       # FFmpeg(mp3/wav) 整段解码 → 16-bit PCM（>180s 拒绝）
│  │  ├─ VoiceChannel.*    # 语音通道：合成→解码→播放 状态机、看门狗、兜底钩子、显式失败信号
│  │  ├─ VoicePlayer.h     # 播放后端接口（单测可注入假播放器）
│  │  ├─ ReplySpeechReader.* # 回复朗读：拆句滴灌、同源替换、热开关
│  │  ├─ ProactiveData.*   # 主动播报数据表：报时台词 120 中/96 英、节日文案、48 支签（生成）
│  │  ├─ FestivalTables.h  # 1900–2100 春节/农历年信息/24 节气日查表（lunar-python 生成）
│  │  ├─ FestivalCalendar.* # 公历↔农历查表、节气日、春节/除夕/复活节/nthWeekday
│  │  ├─ Chime.*           # 语音报时：配置清洗、节奏判定、槽位、口播/气泡文本、台词确定性洗牌
│  │  ├─ Festival.*        # 节日提醒：46 项定义、命中排序、提醒时间/槽位、文案挑选
│  │  ├─ Divination.*      # 每日一签：splitmix64 抽签引擎、状态清洗、气泡/详版/播报文本
│  │  ├─ ProactiveScheduler.* # 主动播报调度：报时/节日 tick、每日一签流程、主动唤醒轮询与退避
│  │  ├─ OcrService.*      # 本地 OCR：ONNXRuntime C++ 推理 + RapidOCR 前/后处理 + 阅读行/提示词 + 异步服务
│  │  ├─ Movement.*        # 漫游可达界 / 朝向滞回 / 步幅量化 / 逐帧位移进度（纯函数）
│  │  ├─ LegacyConfigImport.* # 配置 JSON 归一化（设置页导入/导出共用；旧版一次性导入已于 4.5.2 移除）
│  │  └─ …                 # 其余 core/ 模块（AgentLink / Chime / Festival / OcrService / FunEntry / TickGovernor 等）
│  ├─ platform/           # 平台层：公共头在此，实现按平台分目录（M4-T7，CMake 按平台选源）
│  │  ├─ SoundPlayer.h    # 音效播放 API（win= winmm waveOut 4 路池；linux/macos= aplay/afplay 真实实现 T64）
│  │  ├─ AudioOut.h       # 语音播放 API（win= winmm waveOut 独立设备；其余显式失败）
│  │  ├─ AudioIn.h        # 录音 API（win= winmm waveIn；其余显式失败）
│  │  ├─ RawInputHotkeys.h# 全局热键 API（win= Raw Input 主通道 + RegisterHotKey/低级钩子回退；其余显式失败）
│  │  ├─ ScreenCapture.h  # 主屏截图 API（三平台均为 Qt grabWindow；win DXGI 为可选优化）
│  │  ├─ win/             # Windows 实现（AudioOut/AudioIn/SoundPlayer/RawInputHotkeys/ScreenCapture.cpp）
│  │  ├─ linux/           # X11 XGrabKey 热键、aplay/arecord、XDG autostart、libsecret（T68/T64/T70）
│  │  └─ macos/           # CGEventTap、AudioQueue 录音、LaunchAgent、Keychain、原生窗口行为（T68/T69/T73）
│  ├─ ui/
│  │  ├─ PetWindow.*       # 透明置顶无边框主窗：动画/命中/点击/拖拽物理/待机动作池/自言自语
│  │  ├─ SpeechBubble.*    # 头顶气泡：自动隐藏 + hold/release 暂停恢复
│  │  ├─ SettingsDialog.*  # 设置页（角色/音效/自言自语/行为/DSH 连接/语音）
│  │  └─ ChatWindow.*      # 对话窗（历史/流式回复/工具活动/错误提示/发送与停止/图片附件/文件拖放）
│  └─ app/
│     └─ AppController.*   # 配置 + 主窗 + 托盘 + 设置页 + 对话窗/DSH 客户端 + 语音通道/回复朗读 + 位置/朝向保存
└─ tests/
   ├─ data/ocr_sample.png # M3c-2 OCR 合成样本（800×240 白底两行中文+英文）
   ├─ data/audio_sample.mp3 # M4-T9-2 mp3 解码回归 fixture（24kHz 单声道 1s 正弦，libmp3lame 生成）
   ├─ test_core.cpp        # Qt Test 单测（主窗/DSH/聊天/文件解读等 + 真实 DSH 门控用例）
   ├─ test_voice.cpp       # Qt Test 单测（M3a 语音：文本/TTS/解码/通道/朗读器 + 真实 TTS 门控用例）
   ├─ test_m3b.cpp         # Qt Test 单测（M3b-1：热键/语音输入/手动朗读/音量 + 真实 STT 门控用例）
   ├─ test_m3b2.cpp        # Qt Test 单测（M3b-2：本地 edge 兜底 + 真实 edge 门控用例）
   ├─ test_m3c1.cpp        # Qt Test 单测（M3c-1：报时/节日/每日一签/主动唤醒取件与调度）
   ├─ test_m3c2.cpp        # Qt Test 单测（M3c-2：本地 OCR/阅读行/模型解析/识屏 DSH 端到端）
   ├─ test_agent_link.cpp  # Qt Test 单测（Agent 联动：状态映射 / 桥目录与 custom_agents 清洗 / writer 折叠）
   ├─ test_proactive.cpp   # Qt Test 单测（主动陪伴：白名单 / dHash / 关键词分类 / 限流与冷却预算）
   ├─ test_todo.cpp        # Qt Test 单测（待办：字段归一 / once / daily 触发与跨日宽限）
   ├─ test_uninstall.cpp   # Qt Test 单测（卸载清理：凭据引用 / keep 与 purge / 桥事件保护）
   ├─ test_weather.cpp     # Qt Test 单测（天气：城市管理 / 城市编码 / 搜索与 open-meteo 解析，假 HTTP 出口）
   └─ test_hdr.cpp         # Qt Test 单测（M4-T15：HDR 抓帧纯逻辑，移植旧版 test_screen_capture_hdr_capture.py）
├─ scripts/
│  ├─ verify_all.py       # 全量验证一键脚本：构建 + 12 套 QtTest 分组并行 + 自检（M4-T145，4.5.3）
│  ├─ package_windows.py  # Windows 打包一条龙（windeployqt/DLL/许可/模型 SHA256/自检门禁/ISCC，M4-T9-1）
│  └─ package_posix.py    # Linux / macOS 打包（tar.gz / AppImage / .dmg / .zip，CI 手动工作流调用）
└─ packaging/
   ├─ dsh-pet-desktop-cpp.iss   # Inno Setup 模板（按用户安装；版本由脚本注入，不随版本改）
   ├─ dsh-pet-desktop-cpp.desktop # Linux 桌面入口（AppImage / tar 包随附）
   └─ LICENSE-ZH.txt            # AGPL-3.0 简体中文参考译文（安装器许可页用，非法定文本）
```

## 路线图

| 里程碑 | 内容 | 状态 |
|---|---|---|
| M0 | 工程底座：CMake/Qt 6.12、配置/日志/单实例、透明置顶主窗、托盘、单测、部署冒烟 | ✅ 4.4.85 |
| M1 | 角色动画渲染（webm VP9+alpha / FFmpeg libvpx-vp9、后台线程解码、循环/一次性）、透明区命中、点击回应、拖拽悬空动画、点击互动门禁、头顶气泡（含 hold/release）、点击自言自语与点击音效（winmm） | ✅ 4.4.86 |
| M2a | 待机动作池（转向/随机动作/自动走动 + 漫游可达界与步幅量化/逐帧曲线）、拖拽惯性物理（弹簧跟随/初速估算/抛掷弹跳）、自动自言自语节奏、设置页（角色/音效音量/自言自语/行为）、点击音效按样本音量（winmm waveOut） | ✅ 4.4.87 |
| M2b-1 | DSH 连接配置（`chat.dsh`）、`DshProtocol`/`DshClient`（会话解析、SSE 流式、历史、取消、错误显式）、对话窗（档/角色/会话标题、流式回复、工具活动）、设置页 DSH 连接区、托盘/右键「打开对话…」 | ✅ 4.4.88 |
| M2b-2 | 图片附件上传（`/attachments` + `messages.attachments`，拖入/选择/粘贴）、文件解读（文本文件 → `pet-files` 入口流式解读，18,000 字预算）、会话缺失自愈（两段式 `forget-session` 重置后重试）、真实插件 `slot` 为 id 字符串的档名总览补查 | ✅ 4.4.89 |
| M3a | 语音朗读基础：`SpeechText` 文本清洗与切句、`DshTts`（`POST /pet/v1/tts` + 音频下载 + 本地缓存 + 结论三分）、`AudioClip` FFmpeg 整段解码 PCM、`AudioOut` winmm waveOut 播放、`VoiceChannel` 单通道状态机（看门狗 + 兜底钩子 + 显式失败）、`ReplySpeechReader` 回复拆句滴灌、`chat_reply_voice_enabled` 自动朗读、设置页「语音（TTS）」区、语音期间点击音效 duck | ✅ 4.4.90 |
| M3b-1 | 全局热键（`HotkeySpec` + `RawInputHotkeys`：稳定隐藏窗 WndProc、Raw Input 主通道、RegisterHotKey+低级钩子回退、设置页录制/清除）、语音输入（`VoiceInput` + `AudioIn` winmm waveIn + `DshClient::transcribe` `/pet/v1/stt`，双击确认/60s 上限/失败 pending 重试/截图并发送/气泡 hold/语音回复强制朗读）、手动朗读/停止按钮与 `chat_reply_voice_volume` | ✅ 4.4.91 |
| M3b-2 | 本地 edge 兜底：`EdgeTts`（Qt WebSockets 直连 `wss://speech.platform.bing.com/.../edge/v1`、Sec-MS-GEC v2 令牌、speech.config + SSML、二进制音频帧解析、长文本分片、重试 2 次 + 回落默认音色、磁盘缓存、`NoProxy` 直连）、`AppController` 注入 `VoiceChannel::setFallbackSynth`、`voice_chime_voice/rate/pitch` 配置与设置页「本地兜底音色 / 语速 / 音调」 | ✅ 4.4.92 |
| M3c-1 | 主动播报与唤醒：`Chime`（六种节奏/中文口播与气泡/台词洗牌/自定义台词）、`Festival` + `FestivalCalendar` + `FestivalTables.h`（46 项节日/节气/西方节日、1900–2100 农历与节气查表、提醒时间/槽位/文案池）、`Divination`（48 支签确定性抽签/一轮不重复/等待→揭签）、`ProactiveScheduler`（20s tick 槽位去重、节日语音让位、通道忙覆盖重试、手动入口）、`DshClient::claimProactive`（R26 取件、5s/60s 轮询、退避 ×2 封顶 ×20）、配置旧平铺键 + 设置页「主动播报」分组 + 右键/托盘三项 | ✅ 4.4.93 |
| M3c-2 | 本地 OCR（`OcrService`：ONNXRuntime C++ 1.32.0 + `resources/rapidocr_models` det/cls/rec，RapidOCR 预处理/DB 后处理/CTC 复刻，阅读行与提示词对齐旧 Python）、看看屏幕（`pet-screen`）/ 截图提问（`pet-shot`）热键/右键/托盘全链（截主屏 → OCR → 附截图与 OCR 文本发 DSH → 气泡 + 朗读）、ONNXRuntime 许可随包与自检 91 项 | ✅ 4.4.94 |
| M4-T7 | 平台层按平台拆分：公共头留 `platform/`（调用方 include 不变）、win 实现原样迁入 `platform/win/`（内容零改动）、`platform/linux|macos/` 显式失败桩、CMake `PET_PLATFORM_SOURCES` 按平台选源、截屏下沉 `ScreenCapture`（AppController 一行委托） | ✅ 4.4.95 |
| M4-T8 | 旧版 `config.json` 一次性导入：首次启动（`cpp-config.json` 不存在）按候选优先级（`whale-pet-standalone-*` → `dsh-pet-standalone` → 旧版 webm-chat 变体）发现旧文件，复用 `Config::fromJson` 同一套容错解析导入功能键（50 键清单）、原子落盘、显式日志；**档/绑定/记忆等 AI 配置不导入（红线 1/2/8）、旧文件只读** | ✅ 4.4.96 |（4.5.2 起移除旧版导入：C++ 为全新独立产品）
| M4-T9-1 | Windows 打包链：`cpp/scripts/package_windows.py` 一条龙（windeployqt → 主程序/DLL → 许可随包 → OCR 模型随包 + SHA256SUMS → 内置角色核心素材随包 → 部署自检 99 PASS 门禁 → ISCC 版本注入）、`cpp/packaging/dsh-pet-desktop-cpp.iss`（按用户安装/lzma2/max/CloseApplications=no），安装包 127.6 MB / 部署 258.2 MB；静默安装→装位自检→卸载生命周期实测通过 | ✅ 4.4.97 |
| M4-T9-2 | FFmpeg 自编译裁剪（MSYS2 UCRT64 + libvpx，`--disable-everything` 白名单）：五件套 126 → **约 7 MB**、部署 258.2 → **140.9 MB**、安装包 127.6 → **92.1 MB**；三链解码回归全绿（webm alpha + 新 mp3 fixture + wav）；ONNXRuntime 暂不动 | ✅ 4.4.98 |
| M4-T10 | 7 项周边功能移植：开机自启（HKCU 变体隔离+失效清理）、桌面通知、趣图弹窗、弹弓+扔蛋彩蛋、文件投喂、live 半表达（在线心跳+仲裁+合并窗）、角色包导入、自动更新器（trusted URL+SHA-256）；overlay 拓扑推迟 | ✅ 4.4.99 |
| M4-T11 | 三界面二次元样式：右键/托盘菜单、AI 对话窗、设置窗；配色自适应角色（manifest theme_color 优先，大肥鱼蓝白/小克橙白）；消息气泡化；新 `ui/UiTheme` | ✅ 4.4.100 |
| M4-T11R | 样式返工（用户验收反馈）：设置窗左侧七分类导航 + 白卡片分页（对齐重构前骨架）；对话窗 QTextBrowser → widget 真圆角气泡列表 + 头部状态点 + composer 主题色发送；流式气泡化 | ✅ 4.4.101 |
| M4-T11R2 | 六条验收反馈修复：弹弓方向（旧版口径）+ 发射菜单误触保护窗；设置域对齐旧版（常规/桌宠行为/互动/DSH 连接/功能/更新与关于）+ 悬停对比度；对话窗四入口会话列表（文件识别/识屏各独立记录）；气泡配图（三键同名移植）；菜单树对齐旧版 modern-default-v1（文案+播放动画/切换角色/桌宠控制/工具与帮助） | ✅ 4.4.102 |
| M4-T11R3 | 三条验收反馈修复：弹射站立（不再触发扔蛋旋转）；打包链补彩蛋图片池随包（T11R2 不出图根因）；旧版点击台词朗读（self_talk_speak_enabled） | ✅ 4.4.103 |
| M4-T11R4 | 两条验收反馈修复 + 口径补齐：对话窗打开/切会话贴底（rangeChanged 贴底跟随）；**侧栏 = DSH 会话投影**（fetchPetOverview 拉 /pet/v1/sessions pet-* 行，不写死四入口，失败/空显式态）；切会话拉对应入口历史；非 pet-ai 只读；识屏回合后侧栏即时补行 | ✅ 4.4.104 |
| M4-T12a | 趣图 image_dir 配置项移植（menu_easter_egg_image_dir：相对路径按 assets 根解析，失效回落内置池；设置页字段；legacy 嵌套 dict 展平） | ✅ 4.4.105 |
| M4-T12b | 天气模块移植：纯逻辑（归一化/变体/列表管理/码表/WMO·风向·风级文案/双源解析/预算）+ WeatherService 忙门 + 托盘/右键菜单 + 配置 4 键（knownKeys 62） | ✅ 4.4.106 |
| M4-T12c | 待办提醒移植：TodoItem 模型 + dailyDue 三选一（跨午夜宽限补发/出窗静默盖戳）+ TodoPanelDialog + 30s tick 接线 + 配置 3 键（knownKeys 65） | ✅ 4.4.107 |
| M4-T12d | 主动识屏移植：纯逻辑（fnmatch 白名单/dHash/活动分类/频控熔断/陪伴记忆）+ 前台窗口与闲置平台层 + 窗口矩形抓图 + 8s 心跳观察器（G0–G6 守卫 + TOCTOU 复核）+ 复用识屏管线 + 配置 13 键（knownKeys 78）+ 设置页功能卡 | ✅ 4.4.108 |
| M4-T12e | Agent 联动核心移植（A 层纯逻辑）：DshState 八态 + 事件映射（双保险锁存/reasonKind 分流）+ 真人白名单 + 候选端口 + 写者折叠 + TurnCompletionTracker（代次/绑定表防镜像）+ DshStateConverger（分片/120s 超时/retire 零 success）；tail 监视器与呈现接线待接线轮 | ✅ 4.4.109 |
| M4-T15 | HDR 显示器 DXGI 抓帧（M4-T7 收尾）：HdrConvert 纯逻辑（halfToFloat/65536 项 sRGB LUT/rowPitch 切行成图/逃生门/物理矩形候选）+ win HdrCapture（DisplayConfig HDR 判定 + GDI 定位 + DuplicateOutput1 FP16 → 全零重试 + 格式分流退避 60s/900s + 会话缓存/元数据重建/闲置惰性回收）；capturePrimaryScreen HDR 优先 GDI 兜底（rect 抓图保持 GDI，旧版口径）；新 pet_cpp_hdr_tests 9 passed | ✅ 4.4.110 |
| M4-T16 | 对话窗历史翻页 + DSH 离线兜底：DshProtocol HistoryPage + DshClient fetchOlderHistory（before 游标）+ historyMetaLoaded/olderHistoryLoaded 信号 + ChatWindow「加载更早的消息」行（顶部插入 + 视口锚定 + 防重入）+ showOfflineFallback（保留缓存对话 + 显式提示，设计稿 §6）；test_core 41 passed | ✅ 4.4.111 |
| M4-T17 | 截图提问框选 + 动作条：SelectionOverlay（冻结帧压暗/虚线框/尺寸标签/8px 最小选区/Enter 默认提取文字/Esc 取消/能力闸门置灰）+ 动作条（提取文字→结果对话框 / 问问肥鱼→识屏管线 / 复制图像→剪贴板 / 取消）；AppController 逻辑坐标按 floor/ceil 换设备像素裁剪；test_core 42 passed（翻译动作与跨屏选区记忆未移植，见台账） | ✅ 4.4.112 |
| M4-T18 | 手动免打扰：QuietMode（QuietState + QuietService，四档 15/30/60/120、重选重新计时、暂存 20 条/单条 60 字、状态类穿透白名单、交付确认制汇报）+ 配置 `quiet_minutes_default` + 主动播报（报时/节日）与待办/主动识屏答复气泡免打扰门 + 右键「免打扰」子菜单（剩余时间/默认标注/进行中/提前结束）；test_core 43 passed | ✅ 4.4.113 |
| M4-T19 | 系统工具「回收内存」：MemoryTrim 纯逻辑（阈值归一化/关键进程名单/过滤真值表/编排 + 句柄全路径关闭）+ Windows Win32 API（OpenProcess/EnumProcesses/EmptyWorkingSet/toolhelp32 子进程树）+ 后台服务（QThread + 队列信号气泡 6000ms）+ 右键「回收内存」（仅 Windows）+ 配置 `mem_skip_foreground` / `mem_min_size_mb`；test_core 44 passed | ✅ 4.4.114 |
| M4-T20 | 截图翻译：`core/TranslateService`（百度通用/百度大模型/阿里云通用三供应商异步链 + 签名/分块/错误码表，旧版协议逐点对齐）+ `platform/SecretStore`（Windows Credential Manager，linux/macOS 内存桩）+ `ui/TranslatePanel`（原文/译文/状态/「译为」语言行重翻）+ `SelectionOverlay`「翻译」按钮与能力闸门 + 设置「功能 → 截图翻译」动态供应商卡片 + Config `translation.providers` 迁移；test_core 49 passed | ✅ 4.4.115 |
| M4-T21 | 菜单布局编辑器 + 菜单外观：`core/MenuLayout`（版本化节点树/注册表 26 动作/解析与回退契约/旧 section 物化/新默认动作补回/退役动作清洗）+ `core/MenuAppearance`（旧版同名外观 13 字段清洗）+ `UiTheme::menuStyleSheet(theme,appearance)`/`menuFont`（角色主题/浅/深/跟随系统）+ `PetWindow::showContextMenu` 布局驱动重写 + `ui/MenuLayoutEditor`（拖拽树编辑 + 实时预览 + 工具条）+ 设置「菜单」页（外观 + 编排）+ Config 两键；test_core 54 passed | ✅ 4.4.116 |
| M4-T22 | 台词模式 + Agent 联动本地闭环：`core/PersonaPhrases`（legacy/whale_maid 预设 28 事件嵌入、renderTemplate、PhrasePicker、custom 双层/扁平路由、清洗与迁移）+ `core/AgentLink`（agent_link 清洗、事件归一、AgentEventMonitor：DSH 桥 dsh*.jsonl + 自定义 Agent JSONL 增量 tail + DshStateConverger 边沿）+ AppController 状态→气泡（台词模式）+ 设置「Agent 联动」页（表达风格/自定义台词 JSON/DSH 开关/自定义 Agent 列表）+ Config 三键 | ✅ 4.4.117 |
| M4-T23 | 显示与拖拽输入小项：`ClipPlayer::setSpeed`（帧间隔实时变速）+ `PetWindow` 动态大小（`displayWidth/Height` 按 `m_scale`、`setPetScale` 底边中心锚定、moveSpace/走动 stride/气泡锚点随尺寸）+ 六配置键 `playback_speed` / `scale` / `lock_position` / `shift_drag` / `drop_gravity` / `slingshot_enabled`（Config + knownKeys +6）+ 右键「播放速率」（1.0x–2.0x 每 0.1）/「大小」（320/461/544/640px）/「打开网页版 DeepSeek」（tools_help 首项）+ 默认模板 character 后插 playback_speed/size + 设置「桌宠大小」/「播放速率」/拖拽四勾选；test_core 57 passed | ✅ 4.4.118 |
| M4-T24 | 菜单快捷开关与显示小项：右键「主动识屏」子菜单（5 开关 + 打开设置…，仅 Windows；走 `configToggled` → Config 字段 → watcher 热生效）+ 右键「Agent 联动」子菜单（DSH/Claude/Cursor/OpenCode + 自定义联动 Agent 三级子菜单；`agentLinkToggleRequested` → cleanAgentLink → applyAgentLinkConfig + 开启冒泡）+ `MenuLayout` 注册两动作与默认模板 tools 区位置 + `SpeechBubble::setTextScalePercent`（`bubble_text_scale` 50–300%，字号/列宽等比 + 显示中重排保锚点）+ `pet_opacity`（`setWindowOpacity` 10–100%）+ 设置页两行；test_core 58 passed | ✅ 4.4.119 |
| M4-T25 | 点击气泡「快速对话」：`ui/QuickChatBubble`（360px 圆角浮窗：标题/提示/关闭 + 回复预览 QLabel + 去聊天窗 + 输入框/发送；回车发送、生成中按钮变停止、150 字截断「…（全文见聊天窗）」、`showNear` 桌宠上方/下方夹屏）+ `SpeechBubble::clicked`（左键且非常驻 hold 才发，手型光标）+ `PetWindow::quickChatRequested` + AppController `openQuickChat/onQuickChatSend`（chat.enabled 门、懒建单例、复用 onChatSend/tokenReceived/streamFinished/streamFailed/cancelStream、`UiTheme::quickChatStyleSheet`）；test_core 59 passed | ✅ 4.4.120 |
| M4-T26 | 点击音效包 + 试听：`core/ClickSound`（`ClickSoundPack` clean/JSON、`resolveCandidates` 默认/小黄鸭/单文件/文件夹、`pickCandidate`、`play` 解码缓存 + `SoundPlayer::playPcm`）+ winmm `playPcm16Win`（采样格式变重开、音量 100 免拷贝）+ PetWindow 走音源包 + Config `click_sound_pack` 与 `click_sound_path` 迁移 + 设置「音效音源」下拉/路径/试听（试听不保存）；test_core 60 passed | ✅ 4.4.121 |
| M4-T27 | 窗口行为 + 桌面通知：`ForegroundWindow::foregroundFullscreen`（对齐旧 `_fg_fullscreen_probe`：排除自身/变体/覆盖层工具/shell/Tool 窗 + 几何覆盖整屏且无标题栏或置顶 + SHQueryUserNotificationState 只认 D3D 全屏/演示）+ `core/FullscreenPolicy`（隐藏优先，onProbe/configure 状态机）+ AppController 1Hz `m_fsTimer`（两开关关停表）+ 隐藏/穿透应用与 `m_quiet->setFullscreen` + `systemNotify` 门控 + PetWindow `setFullscreenPassthrough`（WindowTransparentForInput）/`applyCaptureExclusion`（WDA_EXCLUDEFROMCAPTURE，showEvent 重放）/`playBounds`+`clampDragTarget`（allow_cross_screen）+ Config 5 键 + 设置「常规 · 窗口与系统」 | ✅ 4.4.122 |
| M4-T28 | 边缘探头：`core/EdgeProbe`（rotatedBounds / edgeSideAtRest / probeTargetX + EdgeProbeState 六态状态机，注入秒时钟，45°/0.55/0.82/5s/0.35s 常量对齐旧版）+ PetWindow 33ms `m_probeTimer`（贴边静止→Entering→Peeking，窗口放大旋转外接正方形并移出屏缘、paintEvent 旋转/alphaHit 反变换/气泡锚点适配）+ 左键被探头消费（松手拉直/重置，越阈拖动取消并重算偏移）+ onThrow arm 5s 重进 + beginMove/random 门禁 + 缩放/隐藏/回角先收探头 + 菜单 `edge_probe`（pet_controls）与设置「边缘探头」卡片 + Config `edge_probe_enabled`；test_core 62 passed | ✅ 4.4.123 |
| M4-T29 | 彩蛋入口自定义 + 播放动画分类子菜单：`core/FunEntry`（builtinAvatarPath / resolveFunAsset / resolveImageDir）+ `core/AnimationMenu`（groupRandomActions 前缀家族分组，24 条门槛/首字族 ≥3/「更多」余项）+ `ui/OjingjingMenuEntry`（27px 圆头像 + 省略标题 + 指针提示自绘控件）；PetWindow 彩蛋项改 QWidgetAction、播放动画改五类子菜单 + playAnimationByName + AnimMenu 连播；Config +4 键并展平旧嵌套 title/hint/avatar；设置「菜单 · 彩蛋入口」卡片（原趣图目录迁入）；test_core 63 passed | ✅ 4.4.124 |
| M4-T30 | 节日设置补全：`core/Festival`（cleanFestivalBirthday 宽松→MM-DD、birthdayMatches、festivalsOn 生日动态节日排最前、生日默认祝福 + festivalClipKeywords/matchFestivalClip 按节日名/生日关键词匹配随机动作）+ ProactiveScheduler（previewFestival 立即试听、emitFestivalAnimation → festivalAnimationRequested）+ PetWindow::playFestivalAnimation + 设置「节日提醒」页（节日动画/你的生日/自定义中文与西文文案/立即试听）+ Config +2 键（festival_reminder_animation / festival_birthday）；test_core 64 passed | ✅ 4.4.125 |
| M4-T31 | 对话窗 Markdown 渲染：`core/MarkdownView`（preserveLineBreaks + markdownToHtml：QTextDocument::setMarkdown GitHub+NoHTML、围栏/缩进/行内代码保护、裸 URL `<>` 包裹、动作段 token→斜体弱色 span、去 body 字体/Consolas+浅底/标题缩档/链接色）+ ChatWindow 助手气泡渲染与链接可点 + QuickChatBubble 输出渲染（m_shownText 保原文）；test_core 65 passed | ✅ 4.4.126 |
| M4-T32 | 对话窗背景外观：`core/ChatBackground`（九套内置主题/壁纸解析/取景框/填充缩放与偏移/裁切保比/主题纱罩）+ `ui/CropDialog`（拖拽移动/滚轮缩放/重置），ChatWindow 整窗自绘背景 + 明暗叠加 QSS、QuickChatBubble 圆角卡片背景、设置「DSH 连接 → 对话窗外观」6 项、`modern_chat_background*` 读写与经典键回退、随包 assets/chat；test_core 67 passed | ✅ 4.4.127 |
| M4-T33 | 点击动画台词绑定 + 台词 TTS 预缓存：`core/ClickTalk`（档案清洗/点击动画名发现/绑定优先选择/台词汇总）+ `core/SelfTalkVoice`（EdgeTts 与经典缓存键/命中/待合成名单）+ `ui/ClickTalkBindingsDialog` + 设置「互动」页编辑按钮与「台词自动预缓存」开关 + PetWindow/AppController 接入；test_core 68 passed | ✅ 4.4.128 |
| M4-T34 | 播放动画菜单缩略图：`core/AnimationThumbnail`（代表帧 0.62、128px 缩放保 alpha、路径+mtime+大小缓存键、内存 LRU 128 + 磁盘 LRU 256、同键并发单飞、WebM/GIF 解码）+ PetWindow 动画叶子懒加载图标（aboutToShow 触发 ≤2 并发、GUI 线程回填 QAction）；test_core 69 passed | ✅ 4.4.129 |
| M4-T35 | Agent 联动三内置监视器：`core/AgentLinkMonitors`（Claude hooks 授权注入/卸载、Cursor transcript 直读 24h/50 文件/30s 发现、OpenCode SQLite 只读 rowid 增量 + 子代理过滤、统一 JSONL 增量 tail）+ Qt6::Sql 与 qsqlite.dll 随包；test_agent_link 20 passed | ✅ 4.4.130 |
| M4-T36 | 设置页搜索 / 重置 / 导入导出：`core/SettingsSearch`（关键词 + 口语别名、去重保序）+ `core/SettingsIO`（已知键白名单、排除 version、原子写）+ 侧栏搜索框（Ctrl+F/Enter 逐项高亮跳转）与底部重置/导出/导入按钮；test_core 70 passed | ✅ 4.4.131 |
| M4-T37 | 网络信息弹窗 + 功能模块激活：`core/NetworkInfo`（pconline→ip-api、Google/GitHub HEAD、属地判定）+ `ui/NetworkInfoDialog`（非模态单例、后台取数、重新获取）+ `core/FeatureActivation`（13 模块、快照冻结、依赖闭包）+ 右键菜单门控与「网络信息」入口；test_core 71 passed | ✅ 4.4.132 |
| M4-T38 | 功能模块激活运行期门控：`RuntimeGates` + 热键过滤 + live 双闸；停用 `file_interpret`/`vision`/`proactive`/`agent_link`/`live` 后拖文件只投喂、识屏入口与热键不触发、主动识屏观察器暂停、Agent 监视器停、直播轮询停；test_core 71 passed | ✅ 4.4.133 |
| M4-T39 | 对话窗 D103 会话投影修正：侧栏按档分组（档名头 + 每 (入口, 档) 一条会话）；`DshClient::pinSession` + 会话键视图，点开任一会话都能聊且发送/历史进那条会话（解除只锁 pet-ai）；test_core 71 passed | ✅ 4.4.134 |
| M4-T40 | Agent 联动 G2.5 识屏避让：`busyAgentOwnsProcess`（opencode/cursor 进程名、dsh 窗口标题；开关开 ∧ thinking/working）接入 `ProactiveWatcher` G2 与 G3 之间，Agent 正忙时主动识屏跳过；test_agent_link 21 passed | ✅ 4.4.135 |
| M4-T41 | 一键更新下载安装 + 设置「在线更新」页：`Updater` 防重入/进度信号/下载页归属校验/下载回调内存修复；设置页检查更新/下载并安装/打开下载页/进度条/版本说明 + 控制器双向接线；test_core 71 passed | ✅ 4.4.136 |
| M4-T42 | 托盘菜单 6 组补全 + 鼠标穿透开关：快速对话/切换角色子菜单/鼠标穿透/全屏自动隐藏/开机自启/打开 DSH 界面 + 勾选态同步；`mouse_through` 键恢复并兼容旧 `click_through`，用户穿透与全屏穿透叠加；test_core 72 passed | ✅ 4.4.137 |
| M4-T43 | 文件解读「先询问再解读」+ 进度心跳 + 进度汇报间隔：常驻两按钮询问气泡（解读/不用了）、按配置 5–120s 间隔汇报已读字数/耗时、设置页「进度汇报间隔」；test_core 73 passed | ✅ 4.4.138 |
| M4-T44 | 对话窗 classic / modern 双样式：`chat_ui_style` 配置与旧版导入、modern 宽屏侧栏 / classic 手机式顶部会话下拉、设置「对话窗口」选择行、保存即时生效；test_core 74 passed | ✅ 4.4.139 |
| M4-T45 | 无损帧序列播放地基：`core/CharacterPack`（索引解析/采纳闸门/core 闭包/active 指针）、`core/FrameSeqClip`（webp 逐帧 RGBA8888）、`core/ClipPlayer` 目录/文件分派、`core/CharacterLibrary::loadFromPack` 优先发现活动包（失败关闭）；test_core 75 passed | ✅ 4.4.140 |
| M4-T46 | 在线角色包清单与分件下载安装：`core/PackRegistry`（清单解析/可信 URL/文件名净化/版本判定）、`core/PackZip`（ZIP_STORED 安全解包）、`core/PackInstall`（Range 断点续传/SHA-256/事务安装/崩溃恢复）、设置「角色与素材」页 `ui/PacksPanel`（已安装卡片/使用这套/在线卡片/后台下载安装）；test_core 79 passed | ✅ 4.4.141 |
| M4-T47 | 语音报时设置行补全与音量透传：音量（0–100）、edge 音色/语速/音调（与回复朗读双向同步）、立即试听、中英文自定义台词、custom 时间点联动；播报链按 `voice_chime_volume` 播放（回复朗读音量不受影响）；test_core 80 passed | ✅ 4.4.142 |
| M4-T48 | 主动识屏设置细项与陪伴记忆按钮：试运行/最短间隔/仅闲置+闲置秒数/鼠标穿透仍识屏/先兆提示，前台窗口 3 秒采样快捷添加白名单、清空陪伴记忆（`ProactiveMemory::clear`）；test_core 81 passed | ✅ 4.4.143 |
| M4-T49 | 动作间隔与闲置省电降帧：`animation_gap_seconds`（动作/移动后插播氛围步并抑制掷骰）、`idle_low_fps_enabled/threshold`（隔帧呈现 24→12fps，交互即恢复）；test_core 82 passed | ✅ 4.4.144 |
| M4-T50 | 以管理员权限运行 `run_elevated`：`core/Elevation` 纯决策 + `platform/Elevation`（Win `runas` UAC / argv 防环标记）+ main.cpp 锁前分流 + 设置页复选；test_core 83 passed | ✅ 4.4.145 |
| M4-T51 | 角色显示名别名与「重命名当前角色…」：`core/CharacterAlias` 清洗/显示名、`character_aliases` 配置与导入、右键子菜单重命名入口、托盘/气泡别名口径；test_core 84 passed | ✅ 4.4.146 |
| M4-T52 | network_info 纳入菜单布局编排：注册表与 `tools_help` 默认子菜单、开关门控、老布局自动补入；test_core 85 passed | ✅ 4.4.147 |
| M4-T53 | macOS「显示 Dock 图标」`show_dock_icon`：`platform/DockIcon` objc runtime 切激活策略 + 配置/设置页/启动应用；test_core 86 passed | ✅ 4.4.148 |
| M4-T54 | 截图问答浮窗：`core/ScreenAskSession` + `ui/ScreenAskDialog` + 提取文字/翻译「继续提问…」，用户打字点发送才出网；test_core 87 passed | ✅ 4.4.149 |
| M4-T55 | 对话窗置顶 / 跟随 / 输入栏麦克风 / 错误重试：`chat_always_on_top` / `chat_follow_pet` 配置 + `PetWindow::moved` + 转写填框不自动发送；test_core 88 passed | ✅ 4.4.150 |
| M4-T56 | 气泡方案预设：`core/BubbleStyle` 五套预设 + `self_talk_bubble_style` 配置/设置页 + SpeechBubble 配色/形状/避让定位；test_core 89 passed | ✅ 4.4.151 |
| M4-T57 | DSH 桥接插件一键安装/卸载：`core/DshBridge` pnpm 解析、多 profile 安装与 bundles、纯 JSON 卸载、陈旧 link 刷新 + 授权弹窗 + `pnpm_bin`；test_core 90 passed | ✅ 4.4.152 |
| M4-T58 | 录音上限可调：`voice_input_max_seconds` 10–240s 配置/导入 + 设置页 spin + 搜索别名 + 计时改用配置值；test_core 91 passed | ✅ 4.4.153 |
| M4-T59 | 关机 / 注销 / 锁屏 / 挂起保护：`core/SessionGuard` + WebM 解码闸门 + 锁屏降档 + 会话结束收口；test_core 92 passed | ✅ 4.4.154 |
| M4-T60 | Agent 模型可用性追踪：`core/ModelAccessTracker` + `recordObserved` 事件接线 + 按 Agent 分层台词提醒；test_agent_link 22 passed | ✅ 4.4.155 |
| M4-T61 | Agent 台词分层编辑与模板导入导出：`core/PersonaTemplate` + `dialogueScopeSelect` + 一键复制/导入模板；test_core 93 passed | ✅ 4.4.156 |
| M4-T62 | 外部配置热重载与比例位置记忆：`core/ConfigWatcher` + `core/WindowPlacement` + `screen_name`/`rx`/`ry` + screenAdded 恢复；test_core 94 passed | ✅ 4.4.157 |
| M4-T63 | 碰撞设置组与直播捕获兼容：`core/CollisionSettings`（7 键+冲量纯函数）+ `stream_capture_mode` 普通顶层窗切换；test_core 95 passed | ✅ 4.4.158 |
| M4-T64 | Linux / macOS 平台层可移植部分：`core/AutoStartSpec` + `core/PosixAudio` + XDG/LaunchAgent + aplay/arecord/afplay；test_core 96 passed | ✅ 4.4.159 |
| M4-T65 | 卸载清理与安装/卸载前停进程：`core/UninstallCleanup` + `--uninstall-cleanup [--purge]` + Inno `[Code]`；pet_cpp_uninstall_tests 10 passed | ✅ 4.4.160 |
| M4-T66 | 天气设置三行、天气/网络信息菜单置灰与切城即查；test_weather 18 passed + `CharacterAlias` 迭代器修复 | ✅ 4.4.160 |
| M4-T67 | 会话置顶与批量多选：`core/ChatSessionPins` + `ChatWindow` 右键/批量置顶与置顶优先排序；test_core 97 passed | ✅ 4.4.160 |
| M4-T68 | Linux X11 / macOS CGEventTap 全局热键：`core/PosixHotkeys` 纯映射 + 两端原生通道；test_core 98 passed | ✅ 4.4.161 |
| M4-T69 | macOS CoreAudio 录音：`MacAudioFormat` + `AudioQueueNewInput` 16k s16le WAV | ✅ 4.4.161 |
| M4-T70 | Linux libsecret / macOS Keychain 凭据持久化：`core/PosixSecrets` + 两端 `SecretStore` | ✅ 4.4.161 |
| M4-T71 | Linux/macOS 打包脚本与手动触发 CI：`package_posix.py` + `cpp-build-platforms.yml` | ✅ 4.4.161 |
| M4-T72 | 单宠生命周期：`core/PetLifecycle` + `pet_active` + 托盘生成/起名/关闭不退出 + 损坏配置恢复诊断；test_core 99 passed | ✅ 4.4.162 |
| M4-T73 | macOS 原生窗口行为：`core/MacWindowSpec` + `platform/macos/WindowBehavior` + `PetWindow` flags/showEvent 重放；test_core 100 passed | ✅ 4.4.163 |
| M4-T74 | Agent 完成确认与在线/写者存活：`core/AgentCompletionGuard` + `core/WriterLiveness` + `AgentEventMonitor` setDshOnline/retireScope/userMessageObserved；test_agent_link 27 passed | ✅ 4.4.164 |
| M4-T75 | 联动动作链与统一提醒队列：`core/AgentLinkAnim` + `core/AlertQueue` + `SpeechBubble` 按钮 + 审批/提问常驻 | ✅ 4.4.164 |
| M4-T76 | 28 个预设模板键全覆盖、待办三行、台词层记忆、翻译 Esc、OCR 复制不关窗与角色目录迁移；test_core 101 passed | ✅ 4.4.164 |
| M4-T77 | 旧版差距全量修复：历史竞态、提醒交付/通知兜底、快捷对话隔离、口令进钥匙串、选区记忆、设置页气泡抑制、气泡级朗读复制、鸭子成对音效、更新器多镜像、离线历史缓存、流式贴底闸与工具活动折叠；test_core 109 passed | ✅ 4.4.165 |
| M4-T78 | OCR 结果框非模态浮层化（`ui/TranslatePanel` OCR 态 + `QSizeGrip` + 全局 Esc + 复制全文不关窗）；test_core 109 passed | ✅ 4.4.166 |
| M4-T79 | OCR/翻译加载动画占位卡（`LoadingFish` 品牌图标浮动喷泡泡 / 三点回退、轮次身份与收口）；test_core 109 passed | ✅ 4.4.167 |
| M4-T80 | 气泡长文本：`core/BubbleText` 纯函数 + `SpeechBubble` 分页 / 页码 / 行数上限 / 列宽自适应，`showBubbleNotice` 增 sticky；test_core 111 passed | ✅ 4.4.168 |
| M4-T81 | 对话窗 ↔ 桌宠联动（`core/ChatLink` 思考 / 流式 / 回复全文 / 语音绑定 / 通知 + `PetWindow` 点击锁 + 生成头 `ClientVersion.h`）；test_core 113 passed | ✅ 4.4.169 |
| M4-T82 | 素材规则：`CharacterLibrary` no_mirror / 未知分类进动作池 / 「原地」降级 / idle_turn 兼容 + `PetWindow::frameMirrored`；test_core 115 passed | ✅ 4.4.170 |
| M4-T83 | 关于页作者账号：`core/AuthorAccounts` + `SettingsDialog` 作者卡片（外链 / 复制 / 搜索可达）；框选前隐藏自家窗口：`core/WindowHider` + `AppController` 三步与四路还原；test_core 117 passed | ✅ 4.4.171 |
| M4-T84 | 进程关停安全：`PackInstall` 取消谓词 + `PacksPanel` 认领后台线程（析构取消 + join）/ 清单露面才拉 / 抓取出口可注入；测试进程退出码 40/40 干净；test_core 119 passed | ✅ 4.4.172 |
| M4-T85 | 直播捕获兼容：捕获模式下头顶气泡与快速对话成为主窗子控件，快速对话向主窗申请头顶透明余量（脚底不动、隐藏即收回），气泡锚点与位置落盘改用 `contentRect()` / `framePos()`；test_core 122 passed | ✅ 4.4.173 |
| M4-T86 | 右键菜单图标：动作默认矢量图标（`core/MenuIcons`）、布局节点可覆写内置图标 / 本地图片（≤5 MB），勾选状态画到每行右侧（`ui/MenuCheckLayer`），编辑器加「图标…」菜单；test_core 126 passed | ✅ 4.4.174 |
| M4-T87 | 设置页「已修改」标记：`ui/SettingsDefaultMarks` + `SettingsDialog::installDefaultMarks` 登记表（116 个控件 ↔ `Config::defaults()` 出厂值），控件行下挂「· 已修改 · 默认：X」+「改回默认」（只改控件值、保存时写回）；test_core 127 passed | ✅ 4.4.175 |
| M4-T88 | 组描述：`ui/SettingsSectionGuide`（33 个分区标题 → 一句人话 + 「供应商 」前缀兜底）挂在标题下并进搜索索引；经典对话窗独立背景键：`Config::classicChatBackground*` + `chatWindowBackgroundFor` 按窗口风格取生效的那套（去掉 modern 为空回退经典键），设置页背景控件跟随所选风格（切风格先收后放、两套各写各的键），裁切选区形状 `chatbg::viewAspectFor`；test_core 128 passed | ✅ 4.4.176 |
| M4-T89 | 对话窗关闭即销毁：`ui/ReleaseOnCloseHost`（按需建窗、收起后空闲即下一轮销毁、在飞回合挂起到回合结束、重开撤回）；控制器 `m_chat` 换 `QPointer`，`ensureChatWindow` → `wireChatWindow`（接线集中在建窗之后，修掉 M4-T55 起四条接到空指针的死连接）→ `applyChatWindowState`；test_core 129 passed | ✅ 4.4.177 |
| M4-T90 | 桥接安装坏依赖自动修正：`core/DshBridge` 的 `missingDependencySpecs` / `dependencySpecHint`（体检 + 拼进 pnpm 失败的报错）、`suggestPathReplacement`（同目录换版本 / 上层目录改名两类替代路径，有界扫描）、`repairMissingDependencySpecs` + `runPnpmRepairingSpecs`（找得到替代才改、改前备份只留 5 份、失败后修正重试一次）；test_core 130 passed | ✅ 4.4.178 |
| M4-T91 | 设置保存前读盘吸收外部改动 + 保存失败留在窗口：`SettingsDialog::setSaveHandler` → `AppController::applySettingsFromDialog`（落盘失败回滚内存、弹「继续编辑 / 放弃未保存的改动并关闭」）；test_core 131 passed | ✅ 4.4.179 |
| M4-T92 | 对话窗发图回显缩略图 + 点击放大查看（96px 缩略图、非模态原尺寸查看器、点击任意处 / Esc 关闭即销毁；三个发图出口都传图）；test_core 132 passed | ✅ 4.4.180 |
| M4-T93 | 旧版数据目录已装角色 / 角色包发现：`core/CharacterRoots`（`legacyRoots` / `characterDirNames` / `isUsableCharacterDir`）、`CharacterLibrary::load` 增 `legacyRoots` （用户目录 → 旧版根 → 内置素材）、`discoverCharacterIds` 统一角色列表（设置页下拉带 [旧版]）；test_core 133 passed | ✅ 4.4.181 |（4.5.2 起移除旧版目录发现）
| M4-T94 | 提醒队列 / 气泡副标题 / 托盘交互修复：`SpeechBubble` 副标题 + `hideQuietly()`；文件解读确认走 `AlertQueue`（解读/不用了按钮、审批让行）；`model_access`/`llm_error` 优先级 1 + 按 id 定时 + 30s 上限 + 「知道了」摘轮次；恢复显示补投；托盘仅双击切换；test_core 134 passed | ✅ 4.4.182 |
| M4-T95 | 功能模块激活依赖语义对齐：缺硬依赖进 blocked 不可用、不替用户启用前置；快照与落盘只存归一化用户选择（不代写 pinned / 前置）；test_core 134 passed | ✅ 4.4.183 |
| M4-T96 | 角色与素材页整包改造（第四轮差距 A1 / B7 / B8）：整包一卡 + 整包一个下载按钮（缺分件才下、磁盘预检、装完删压缩包、失败重试按钮保持可点、跨重铺续画进度）、本地 zip 安装入口（part.json 身份定向）、TargetLock 目录互斥锁、已装判定（凭证 sha256 / 分件目录齐全）与 packName 标题、人话错误；test_core 136 passed | ✅ 4.4.184 |
| M4-T97 | 识屏纯视觉 / 多屏虚拟画布 / 768 JPEG（第四轮差距 B9）：`ScreenCaptureAll::captureAllScreens` + `composeVirtualDesktop`（全显示器物理几何拼接、屏间留黑）、看看屏幕与语音截图并发送改发 768px JPEG q70 `screenshot.jpg`、识屏管线去本地 OCR 与 OCR 文本注入、`buildLookUserText` 对齐旧版纯视觉话术；test_core 137 passed | ✅ 4.4.185 |
| M4-T98 | 角色显示名读 manifest 与菜单别名刷新（第四轮差距 B10）：`CharacterLibrary::manifestDisplayName`（用户别名 > 活动包 / videos manifest name > cid）、托盘 aboutToShow 逐项刷新别名文字、右键切换角色与设置页下拉同口径；test_core 138 passed | ✅ 4.4.186 |
| M4-T99 | 托盘按 chat.enabled 收敛对话入口（第四轮差距 B11）：`applyTrayChatVisibility` 纯函数按 chatEnabled 显隐 AI 对话 / 快速对话 / 打开 DSH 界面，no-chat 仅留网页版入口；test_core 139 passed | ✅ 4.4.187 |
| M4-T100 | 功能页模块卡信息对齐与勾选禁用联动（第四轮差距 C12 + M4-T95 遗留）：徽标/desc/对应/待重启生效/依赖提示小字、主动识屏勾选框随看看屏幕禁用、FeatureSpec 补齐元数据与 blocked 详细解算；test_core 140 passed | ✅ 4.4.188 |
| M4-T101 | 设置行标签对齐旧版（第四轮差距 C13）：动作等待间隔 / 两次搭话至少间隔 / 最短间隔·最长间隔 / 候选内容；test_core 141 passed | ✅ 4.4.189 |
| M4-T102 | 设置搜索接模块别名与未激活重定向（第四轮差距 C14）：FeatureSpec.search_aliases 入索引、未激活模块设置键重定向到功能卡（或可点前置）、修匿名键按卡重置冲突；test_core 142 passed | ✅ 4.4.190 |
| M4-T103 | 菜单布局编辑器「移动到」与状态列细分（第四轮差距 C15）：非拖拽跨子菜单移动、五态状态列 + 位置列；test_core 143 passed | ✅ 4.4.191 |
| M4-T104 | EdgeTts 失败分类人话与诊断行（第四轮差距 C16）：TtsDiagnostics::describe_failure（403/超时/代理/无音频/HTTP N + type/version/http/route）接入 EdgeTts；m3b2 12 passed | ✅ 4.4.192 |
| M4-T105 | 第四轮差距收尾 / 工程验收清单（C17）：跨平台静态核查 + 全量验证快照 + 真机验收清单（不 bump 版本，与既有排查轮一致） | ✅ 4.4.192 |
| M4-T140 | 文档表述去上游化：README 顶部改以 C++ 主线为口径、历史版本与来源说明归档文末「历史版本说明」；AGENTS 标明 `cpp/` 为主线、Python 规则仅改 `pet/` 时适用；`AuthorAccounts` 注释措辞；无运行期代码变化 | ✅ 4.4.227 |
| M4-T142 | 统一产品版本号：退役独立 C++ `0.15.x` 版本线，桌宠与 C++ 共用 `4.5.N`（新线自 `4.5.0` 起）；`pet/__init__.py`、`cpp/CMakeLists.txt`、安装包、关于页、请求头、更新检查全读 `4.5.0`；`UPSTREAM.md` / AGENTS 版本规则同步；十二套 340 passed | ✅ 4.5.0 |
| M4-T141 | 来源表述与作者账号收口：界面作者账号只留机主三行（去掉原作者 GitHub 链接，署名保留在 `NOTICE` / `THIRD_PARTY_NOTICES.md`），C++ / Python 两套设置与引导文案同步；README / `UPSTREAM.md` / `NOTICE` / `THIRD_PARTY_NOTICES.md` / AGENTS 表述改为「基于原作作品用 C++ 重构」，MIT 版权与许可原文原样保留；十二套 340 passed | ✅ 4.4.228 |
| M4-T160 | 旧名标识退役 + 随包声明对齐：CMake 工程 / 目标名 `whale_pet_cpp` → `dsh_pet_desktop_cpp`（产物名不变）、Windows 热键窗口类 `DshPetDesktopCppHotkeyWindow`、macOS 包标识 `io.github.pangbaix.dsh-pet-desktop-cpp`、`.desktop` `Comment`；打包脚本补带仓根 `LICENSE` / `NOTICE` 与 Qt LGPLv3 / GPLv3 全文（此前部署目录两者皆无），`THIRD_PARTY_NOTICES.md` 按 C++ 主线改写（新增 Qt 第 11 节、libvpx / winpthreads 许可全文、受版权语录按 C++ 实际条目列来源）；`.gitattributes` 让第三方许可原文不做行尾转换；两个 UI skill 指针改指 C++ UI；十二套 317 passed、自检 112 PASS | ✅ 4.5.18 |
| M4-T159 | 气泡跟随桌宠拖拽：`PetWindow::syncBubbleAnchor` 在 `setDrawDelta` / `syncPositionNow` / 托盘恢复时先刷新 `m_anchorRect`（`visibleContentRect()`）再 `moveAnchor`，修拖拽时气泡停在旧锚点（对齐旧版 `SpriteBubbleFollower`）；`test_core` 新增 `bubbleFollowsPetWindowDrag`；十二套 317 passed、自检 112 PASS | ✅ 4.5.17 |
| M4-T158 | 自言自语气泡方案收敛：只保留暖黄 `classic_top` / 柔蓝 `soft_blue_top`，新增默认 `follow_theme`「跟随角色主题」（`effectiveStyle`：dafeiyu 系→柔蓝、xiaoke 及其他→暖黄，显式选择不被覆盖）；设置页三项下拉，`PetWindow` / `AppController` 快捷聊天泡按角色解析下发；十二套 316 passed、自检 112 PASS | ✅ 4.5.16 |
| M4-T157 | 外部配置变更不再回写根治「拒绝访问」弹窗：`AppController::applySettings` 增 `persist` 开关，`ConfigWatcher::externalChanged` 与设置窗 `externalConfigWritten` 只应用不回写（独立设置进程写盘不再撞句柄）；`ConfigStore::save` 对 `open`/`commit` 的 `PermissionsError` 统一 5 次 40–200ms 退避重试；十二套 316 passed、自检 112 PASS | ✅ 4.5.15 |
| M4-T156 | 仓库结构收口：旧版 Python 桌宠代码移入本地 `python/`（与 `cpp/` 同级、被 `.gitignore` 忽略）并从 git 删除；保留 C++ OCR 模型 `resources/rapidocr_models` 及共享 `assets/` / `docs/` / `packaging/` / `integrations/` / `packs-index.json` / C++ CI 与 `scripts/ledger_index.py`；以后只提交 C++ 版本；十二套 316 passed、自检 112 PASS | ✅ 4.5.14 |
| M4-T155 | 按用户裁定改回 xiaoke 原拖拽动作：撤销 M4-T153 的 `replaceCroppedDragClip()`，源片中段头顶平切暂保留后续再处理；`test_core` 改 `xiaokeOriginalDragClipKept`；十二套 316 passed、自检 112 PASS | ✅ 4.5.13 |
| M4-T154 | 配置保存 `QSaveFile::commit` 偶发 Windows「拒绝访问」有界重试（3 次 40/80ms 退避，仅 PermissionError），避免误弹保存失败通知；十二套 316 passed、自检 112 PASS | ✅ 4.5.12 |
| M4-T153 | xiaoke 提起头顶缺失真正修复：拖拽源片「原片头发出框」中段 f_0021..f_0106 源帧 y=94 平切（顶行 ~60px 实色），属素材问题；`CharacterLibrary::replaceCroppedDragClip` 替换为同包完整「左转漂浮前进」，回退 R82/R83 无效的贴边余量；`test_core` 新增 `xiaokeCroppedDragClipReplaced`；十二套 316 passed、自检 112 PASS | ✅ 4.5.11 |
| M4-T152 | 拖拽贴边上沿安全余量：`PetWindow::bodyWindowLocalRectForClamp` 在拖拽/抛掷时仅把贴边矩形上沿预留 16 画布像素并取当前帧可见轮廓更高上沿，修 xiaoke 提起贴屏幕上沿仍裁头顶（R82 只并当前帧轮廓，物理弹簧在 drag 帧到位前已定住位置）；左右/底部保持 body_box 不变；`test_core` 新增 `xiaokeDragClampKeepsVisibleHeadOnScreen`；十二套 316 passed、自检 112 PASS | ✅ 4.5.10 |
| M4-T151 | 对话窗 UI 收口与拖拽头顶不裁：去掉品牌名前的圆形姓氏徽标、附件按钮改纯加号图标（29×29）、删除麦克风左侧「停止」按钮及其 `stopRequested` 连线、每条助手回复下改旧版喇叭图标按钮（朗读中换静音叉号）；`PetWindow::bodyWindowLocalRectForClamp` 拖拽时并上当前帧可见轮廓，修 xiaoke 提起贴屏幕上沿头顶裁切；一并落地在途 D97 对话窗对齐改动；十二套 315 passed、自检 112 PASS | ✅ 4.5.9 |
| M4-T150 | 配图池目录改名与 xiaoke 透明图标：`assets/big_blue_fat_fish` → `assets/dafeiyu`（`FunEntry::characterPoolName` / `builtinAvatarPath` / `legacyGlobalAvatarPath`、`Config::defaults().menuEasterEggAvatar`、`SettingsDialog`、`package_windows.py`、`.gitignore`、README）；`assets/xiaoke/小克-Q版高清原图.png` 抠绿幕转 RGBA 透明并重生成 16–256 透明 `icon.ico`；`test_core` 断言同步；十二套 315 passed、自检 112 PASS | ✅ 4.5.8 |
| M4-T149 | 配图池文件夹分类：dafeiyu 系 → `dafeiyu`（R81 改名，原名 big_blue_fat_fish）、xiaoke 系 → `xiaoke`、未指定 → `other`、所有角色共用 `General`（互动-图片目录默认 `assets/General`）；`FunEntry::characterImageDirs` / `characterPoolName` / `characterAvatarPath`；旧配置标题「厉害了我的鲸」自动迁移；新增 `assets/xiaoke`（原图 + 多尺寸 icon.ico）、`assets/other`、`assets/General`；`PetWindow` 托盘图标保留多尺寸；`test_core` 新增 `characterPoolFoldersAndTrayIcon`；十二套 315 passed、自检 112 PASS | ✅ 4.5.7 |
| M4-T148 | 彩蛋/气泡配图按角色包隔离、托盘图标随角色、菜单收紧：`funentry::characterImageDir` / `characterAvatarPath`（旧全局池只属 dafeiyu，其他角色不跨包回落、无图纯文本）；`PetWindow::refreshTrayIcon` + 托盘同步；「厉害了我的鲸」→「厉害了我的宝」（22 处）；`MenuAppearance` 圆角 10 / 字号 12、QSS 行高内边距与 16px 图标槽位、彩蛋首项 34×200；`test_core` 新增 `characterScopedFunAssetsAndTrayIcon`；十二套 315 passed、自检 112 PASS | ✅ 4.5.6 |
| M4-T147 | 未安装 DSH 直接提示不装：开启 DSH 联动前置检测（非占位真实 profile 或 DSH 在线），无 DSH 弹「未检测到本机安装或运行 DSH…」并回滚开关，不补空壳 profile、不跑 pnpm；`core/DshBridge` 新增 `hasDshProfile` / `detectDshOnline` / `hasDshInstalled` / `missingDshHint`；`test_core` 新增 `dshMissingGuard`；十二套 338 passed、自检 112 PASS | ✅ 4.5.5 |
| M4-T146 | 自检提速：复用单一 `PetWindow` 实例与主窗素材索引（去掉独立 `CharacterLibrary::load` 与两次重复窗口构造），自检 2.4s → 0.93s（112 PASS 不变）；慢点计时默认开启（相邻检查 ≥100ms + 总耗时，`PET_SELFTEST_TIMING=0` 关闭）；增量全量验证（改 2 个源文件）31.4s | ✅ 4.5.4 |
| M4-T145 | 全量验证提速：MSVC `/MP` + `pet_cpp_core` PCH + `cmake --build --parallel`（clean 构建 218s → 78s）；新增 `cpp/scripts/verify_all.py`（主套 183 函数按 16 组并行 + 其余 11 套并行 + 自检；测试 95s → 15s；增量全量 17s / clean 全量 95s）；`test_core` 钥匙串条目按进程号隔离；自检 `PET_SELFTEST_TIMING=1` 慢点诊断；12 套 313 passed / 4 skipped、自检 112 PASS | ✅ 4.5.3 |
| M4-T144 | 移除全部旧 Python 版兼容逻辑：删除 `ConfigStore::importLegacyFrom` / `legacy::candidatePaths` / `roamingBaseDir` / `charroots::legacyRoots` 与 `legacyRoots` 参数贯穿、`CharacterMigration` 旧角色 id 迁移、旧变体自启与卸载清理清单及对应测试；12 套 QtTest 全绿、自检 112 PASS | ✅ 4.5.2 |
| M4-T139 | 第十四轮残余差距 3 项收尾：事件载荷有界裁剪（`AgentEventProtocol` 16KB/2000 字符/语义键保护/拒绝溢出，接入监视器）、媒体元信息跨运行磁盘缓存（`MediaCache` 临时文件+锁+上限+清扫+合并，`WebmClip` 接入）、`agent_link.thinking_text(s)` 旧配置兼容（thinking 气泡优先级与 `{name}` 替换）；十二套 340 passed | ✅ 4.4.226 |
| M4-T138 | 第十三轮残余差距 D1–D3 收尾：抛掷飞行期气泡门禁（起飞静默收气泡、飞行期统一禁弹、提醒队列不丢、落地补投）、普通拖拽 8ms 合帧与 moveEvent 0ms 同帧合并（起手/松手关键帧强制同步）、macOS 关闭 Dock 图标气泡+托盘恢复提示；十二套 338 passed | ✅ 4.4.225 |
| M4-T137 | 实机部署验收与供给诊断：真实 Windows 平台 deploy 自检 124 PASS + `perf.json` 落盘；隔离资产/数据目录首次启动 24s 发布 241 帧 `idle` 世代；旧版角色包优先加载时按预期跳过供给；`AppController` 供给排期/开始/跳过/空闲 qInfo 日志；十二套 335 passed | ✅ 4.4.224 |
| M4-T136 | 帧序列首跑自动供给：`core/FrameseqProvision`（sha256 世代/递归扫描/采纳闸门/供给序/迁移配额/120s 预算/退避/磁盘余量/QLockFile/退役宽限/在用保护/原子发布/白底反解 v6 + Pillow 精确扩散/进程内 libvpx 解码+Qt WebP 无损编码），`AppController` 5s 后后台 worker（取消/锁重试/切换排期）与 `rescanFrameseq`；十二套 335 passed | ✅ 4.4.223 |
| M4-T135 | macOS Dock 重新激活恢复与置顶层级重放：`scheduleNativeWindowHints`（立即 + 0/40/160ms 重解析 winId），`PetWindow` 置顶切换/showEvent 延迟重放、`aboutToHide` 与 `applicationStateChanged` 后置顶恢复、隐藏 arm 后 Dock 激活一次性 show（`DockReactivateGate`）；十二套 334 passed | ✅ 4.4.222 |
| M4-T134 | AC / 电池分档 tick governor：`core/TickGovernor` 四档状态机 + 400ms 动能尾巴 + 800ms 降档滞回，Windows `GetSystemPowerStatus` 映射/5s 缓存/异常按 AC，V-6 间隔公式与 AC T1 满速/电池 42ms 语义；十二套 333 passed | ✅ 4.4.221 |
| M4-T133 | 性能诊断与卡顿监控：`core/PerfStats` 默认关闭/环境开关/JSON+日志/退出 dump，`core/MemDebug` 计数/采集器/弱 reader/进程内存与媒体采集器，`core/GuiStallSampler` 50ms 环形活动样本/冻结现场 dump，`ClipPlayer`/`MediaCache`/`PredictivePrewarm`/`PetWindow` 打点与 GUI 看门狗；十二套 332 passed | ✅ 4.4.220 |
| M4-T132 | 多屏错峰走廊与贴边：`core/WindowPlacement` 新增多屏快照/`bandBounds`/`QRegion` 覆盖/最近屏吸附/走廊落位/抛掷带活动区，`PetWindow` 拖拽抛掷过空洞、四收口点吸附、多屏 `isAtGround` 与抛掷边界刷新；十二套 331 passed | ✅ 4.4.219 |
| M4-T131 | 流式回复打字机：`ChatWindow` 18ms 打字机（自适应 1–10 码点、权威全文公共前缀对齐、排空后收尾、取消/错误/清空/关窗清缓冲）+ 流式慢 Markdown 渲染 50–250ms 节流；十二套 330 passed | ✅ 4.4.218 |
| M4-T130 | 预测预热 / 后台预热管线对齐：`core/PredictivePrewarm` 移植旧版 `predictive_prewarm.py`（30/10/40/20 掷骰、帧驱动提前触发/消费、divisor 修正、move 豁免），`ClipPlayer` 帧数/帧号元数据，`MediaCache` pinned 高优首帧，`PetWindow` 后台高/低优先级预热队列与交互让路/隐藏暂停/代次取消；十二套 329 passed | ✅ 4.4.217 |
| M4-T129 | DSH 桥接增强 PATH 发现：`core/NodeRuntime` 移植旧版 node_runtime（Windows 注册表环境/PATH、`%VAR%` 展开、nvm/nvm-windows/fnm/volta/bun/yarn/pnpm/scoop/choco 目录、全局 node_modules 根），`DshBridge` 发现 node/pnpm、全局根布局、目录提示与子进程 PATH 接线；十二套 328 passed | ✅ 4.4.216 |
| M4-T128 | 气泡平滑移动 / 翻页淡入淡出 / 呼吸轮廓校正：`SpeechBubble` 离散修正 260ms OutCubic 滑动（`PetWindow` 连续跟随直移）、翻页 110ms 淡出→换字圆点→150ms 淡入（换内容/隐藏打断复位）、`BubbleStyle::breathSurfacePath` 轮廓包围盒 + `visual_gap=7` 修正与超高顶边夹取；十二套 327 passed | ✅ 4.4.215 |
| M4-T127 | 右键菜单避宠落位 / 滑入动画 / 预热让路：`core/ContextMenuPlacement` 右→左→四角最小重叠 + LTR，`PetWindow::showContextMenu` 避宠摆放、140ms OutCubic 滑入、菜单期间 `MediaCache` 交互让路闸门与预热计时跳过；十二套 326 passed | ✅ 4.4.214 |
| M4-T126 | 对话窗靠宠打开 / 跟随布局：`core/ChatPlacement` 四向候选 + 夹取 + 最小遮挡兜底 + 紧凑屏缩宽，`PetWindow::visibleContentRect` alpha 可见框，`ChatWindow::positionNearPet` 打开即靠宠摆、跟随 40ms 去抖；十二套 325 passed | ✅ 4.4.213 |
| M4-T125 | 点击 / 弹弓回弹 Q 弹挤压动画：`core/Squash` 纯函数（点击底中锚定、弹弓回弹中心锚定 + bounds 夹取），`PetWindow` 220ms 精确节拍、点击/发射/取消触发、绘制与 alpha 命中同步；十二套 324 passed | ✅ 4.4.212 |
| M4-T124 | 第十三轮旧版差距 P3 非 Windows 快捷键不支持提示与禁用：`hotkey::platformSupported`，非支持平台显示不支持说明并禁用热键录入/录制/清除控件、保留既有值保存；十二套 323 passed | ✅ 4.4.211 |
| M4-T123 | 第十三轮旧版差距 P3 右键语音报时/节日提醒开关标签翻转：启用态显示「关闭…」、关闭态显示「启用…」，保持勾选态；十二套 322 passed | ✅ 4.4.210 |
| M4-T122 | 第十三轮旧版差距 P3 节日自定义文案（折叠）可折叠组：自定义文案 + 立即试听默认折叠，展开/收起按钮与搜索命中自动展开，试听/保存链路不变；十二套 321 passed | ✅ 4.4.209 |
| M4-T121 | 第十三轮旧版差距 P3 聊天附件按路径去重：待发送图片附带规范源路径表，图片/文本附件重复路径忽略（canonicalFilePath 兜底 clean absolute），移除/清空同步维护；十二套 320 passed | ✅ 4.4.208 |
| M4-T120 | 第十三轮旧版差距 P3 move_strides 数值项与曲线校验：共用 `loadMoveStrides` 支持数值项 / 对象 stride，曲线校验 >=2 有限数、范围 [0,1]、单调不减、首 0 尾 1（违规仅丢曲线保留步幅）；十二套 319 passed | ✅ 4.4.207 |
| M4-T119 | 第十三轮旧版差距 P3 传统角色 frameseq 世代采纳与 FrameSeqClip meta 兜底：`CharacterLibrary::adoptFrameseqGenerations` 递归扫描并校验源 sha256 / 编码档 / meta 戳 / 磁盘帧数，命中即填 `sequencePath`（`playbackPath()`/`playbackPathFor()` 走帧序列，`path` 保留源 webm）；`FrameSeqClip::open` 缺/坏 meta 或非法 fps/frames 回退 24fps 与 `f_*.webp` glob；十二套 318 passed | ✅ 4.4.206 |
| M4-T118 | 第十三轮旧版差距 P2 live/主动搭话语音绑定气泡与「主动搭话」副标题：`ChatLink::setTaggedBubbleHandler` / `showSpeechBoundBubble` 复用末句念完收起与点击锁、live 回复带来源副标题/配色的朗读绑定、主动搭话挂「主动搭话」副标题、`ReplySpeechReader::feed` 返回是否入队并在失败时解绑、8s 普通气泡兜底；十二套 317 passed | ✅ 4.4.205 |
| M4-T117 | 第十三轮旧版差距 P2 聊天窗会话管理 / 经典模式 / 无边框标题栏与缩放：无边框自绘可拖标题栏（双击最大化/还原）、最小化/关闭、四边四角缩放 + `QSizeGrip`、现代侧栏 + 经典行的新建/改名/删除/清空会话按钮（DSH 托管提示）、多选批量删除；十二套 316 passed | ✅ 4.4.204 |
| M4-T116 | 第十三轮旧版差距 P2 功能激活设置投影与独立设置进程冻结：`freezeForSettingsProcess` / `snapshotEnvValue` / `pendingEnabled` / 未知 ID 保留，主进程启动不主动写盘并透传快照，`--settings` 冻结快照；文件解读未激活不构造卡片不写键、Agent 联动未激活不写 `agent_link`、live/agent_link 卡片归位业务页；十二套 315 passed | ✅ 4.4.203 |
| M4-T115 | 第十三轮旧版差距 P2 4 项收尾：多待机动画池（`idle/` 多条全量入池 + 随机待机避开当前 + 菜单/名称解析全覆盖）、抛掷飞行期动画速率（8ms 物理子步 + 低速暖片段切换 + 落地/切片段复位）、GIF 逐帧延时（`QImageReader::nextImageDelay` + `ClipPlayer` 帧队列）、manifest 分类字段与扁平目录关键词兜底（根目录未分类片段进随机池）；十二套 314 passed | ✅ 4.4.202 |
| M4-T114 | 第十二轮旧版差距 P1 3 项收尾：身体框贴边落位（虚拟帧 + 绘制偏移，`WindowPlacement::placeByBody` + `PetWindow` 全路径接线）、菜单编排删除子菜单子项保留上移、并发审批/问题提醒按来源+会话+身份精确收尾（`AlertQueue` + `AppController` `user_action`/`approval/resolved`/`interaction/resolved(kind)`）；十二套 313 passed | ✅ 4.4.201 |
| M4-T113 | 第十一轮旧版差距 4 项收尾：配置目录跨进程写锁与锁内三路合并（`core/ConfigWriteLock` + `ConfigStore::save`）、macOS Dock 右键菜单（`core/DockMenuSpec`）、点外部关闭菜单守卫（`core/OutsideClickDismiss`）、GIF 形象播放（`ClipPlayer::GifDecoder` + `CharacterLibrary` 扫描 `*.gif`）；修正 README 抽签虚报与 ZIP_STORED 过期口径；十二套 312 passed | ✅ 4.4.200 |
| M4-T112 | 第十轮旧版差距 4 项收尾：逐事件自定义台词文本框（折叠组 + JSON 双向同步 + 搜索自动展开）、台词预缓存本地情绪音色服务尝试链（`DSH_PET_TTS_URL` → `/health` + `/tts` + 经典 wav 缓存 + 离线落回 EdgeTts）、设置页独立进程隔离（`--settings` / `settings.lock` / 重置指令 / 热重载 / 提权防环）、设置搜索别名补齐与重复清理；十二套 308 passed | ✅ 4.4.199 |
| M4-T111 | 第九轮旧版差距全量收尾：配置 slot0/嵌套/音量与重置、录音听写/取消/关窗/抑制、槽位解析刷新、工具块换行、朗读优先级、预合成、识屏暂停、天气编码、台词模板元数据、搜索别名/导航、配图回退、隐藏提示、on_top 行、侧栏开关、快捷聊天气泡样式 | ✅ 4.4.198 |
| M4-T110 | 第八轮旧版差距 B5–B12：聊天多行输入/IME/粘贴启发式/文件 URL + 附件 chip、天气添加城市手填兜底与重名标签、文件解读扫描预算与提示、默认右键菜单对齐旧版模板、快捷聊天活动提示与 caret、天气城市空态/删除子菜单、会话右键菜单与待办面板非模态即时保存/行内编辑 | ✅ 4.4.197 |
| M4-T109 | 第八轮旧版差距 A1–A4：AlertQueue 64 上限与溢出裁决（拒收低优先级/淘汰最旧最低优先级/overflow 计数+warning）、免打扰汇总走提醒队列 lifecycle、自言自语避让提醒在屏、抑制解除恢复（普通结束推进/存活重挂）；test_core 新增 2 用例 | ✅ 4.4.196 |
| M4-T108 | 第七轮旧版差距 7 项收尾：应用图标 / 图片分配上限 / Qt 插件路径消毒 / 每日一签免打扰 / 待办面板保存 + 摘要 + 触发戳复位 / 气泡占用期自言自语让路 / 点击台词语音门禁 / 提醒队列免打扰 / 通知常显属性；test_core 149 passed，十二套 298 passed | ✅ 4.4.195 |
| M4-T107 | 第六轮旧版差距 4 项收尾：聊天窗文本附件与当前会话上下文、TTS 降级/失败头顶提示、live 来源徽标与分源配色；test_core 145 passed，十二套 293 passed | ✅ 4.4.194 |
| M4-T106 | 第五轮旧版差距 4 项收尾：小键盘热键录制、ZIP_DEFLATE 本地安装、崩溃取证、5 个性能/预热键（MediaCache + 预测预热 + 回收）与 README 过期口径同步；test_core 145 passed | ✅ 4.4.193 |
| M4-T9-3 | Linux / macOS 打包与 CI（T68–T71 已实现 `package_posix.py` + `cpp-build-platforms.yml`，目标机实跑待验） | ✅ 4.4.161 |

> M3c 全部完成（M3c-1 4.4.93 + M3c-2 4.4.94）；M4-T7（4.4.95）/ M4-T8（4.4.96）/ M4-T9-1（4.4.97）/ M4-T9-2（4.4.98）/ M4-T10（4.4.99，7 项周边功能移植：开机自启、桌面通知、趣图弹窗、弹弓+扔蛋彩蛋、文件投喂、live 半表达、角色包导入、自动更新器——overlay 拓扑评估后单独立项）/ M4-T11R4（4.4.104）对话窗贴底与会话投影完成；M4-T12（4.4.105–4.4.108）旧版缺失功能逐项移植（趣图 image_dir / 天气 / 待办提醒 / 主动识屏）完成；第四轮差距审计 A1–A6 / B6–B11 / C12–C16 已随 M4-T94–T104 全部收口，余 C17 真机验收项见下节。

> 与 M0/M1 路线图的差异：原 M2 把「全局热键」和「档/会话/DSH 桥接」都列在一起。热键的五个动作
> （看看屏幕、截图提问、语音录音/发送/截图发送）全部依赖 M3 的语音与 OCR/截图能力，
> 所以在 M3 与动作一起接入；M2 拆成 M2a（行为、设置、音效）、M2b-1（DSH 连接/桥接/对话窗）与
> M2b-2（文件解读/图片附件/自愈）。档与角色卡本体由 DSH 插件管理，桌宠只显示 `sessions` 响应里的档名/角色卡名/标题。

### M3b-1 已知限制

- 热键「看看屏幕 / 截图提问」已由 M3c-2 接上本地 OCR + DSH 识屏（见 M3c-2 已知限制）；「截图并发送」当前用 Qt 主屏 `grabWindow(0)`（M4-T7 起经 `platform/ScreenCapture` 下沉，DXGI 为可选优化）。
- 语音输入依赖 DSH 插件配置的 STT 链；录音设备/占用/无麦克风显式报错；Linux X11 XGrabKey + aplay/arecord、macOS CGEventTap + AudioQueue 已由 T68/T69 实现（目标机编译实跑待验）。
- 自动朗读覆盖对话窗回复（`chat_reply_voice_enabled`，默认关）+ 手动「朗读」最近一条回复；M4-T77 起每条助手气泡可单独「朗读这条 / 再点停止」并一键复制原文；语音输入触发的回复强制朗读。
- 播放仅 Windows winmm `waveOut`（4 路池，连点/鸭子成对音效不互相顶掉）；语音音量设置 0–100（默认 100，点击音效语音期间 duck 到 30%）；录音上限默认 60 秒、10–240 秒可调（到上限取消丢弃）。
- 设置页为 Qt 原生控件表单（含搜索/重置/导入导出与菜单外观）；DSH 连接口令只存系统钥匙串 `dsh-pet-desktop-cpp:dsh/token`（4.5.1 起硬改名、旧条目不再读取，不落 `cpp-config.json`）；对话窗只拉最近 50 条历史（带「加载更早」游标分页 + 最近 50 行只读离线缓存）。
- 本机 DSH 若只监听局域网地址（如 `192.168.1.170:3001`），设置里的 DSH 地址要填该地址而不是默认 `127.0.0.1:3001`。
- 抛掷边界按整窗矩形；`events/` 已由 M4-T82 递归并入随机动作池；点击音效支持 WAV/MP3/OGG/FLAC/M4A（FFmpeg 解码），小黄鸭 `Ya1`/`Ya2` 按按压/松开成对衔接播放。
- 解码/预热调优（R37）：`media_prewarm` / `first_frame_cache_max_mb` / `predict_prewarm_lead_ms` / `ffmpeg_recycle_minutes` / `experimental_shared_decode` 五键已落地为首帧 LRU 缓存、预测预热与圈边界解码器回收（仅高级配置手改，无设置 UI）。
- 包体已由 T9-2 瘦身为裁剪 FFmpeg 五件套约 7 MB（安装包 92.1 MB，部署 140.9 MB）；ONNXRuntime 约 19.6 MB 为官方 CPU-only 最小形态。

### M3c-1 已知限制

- 免打扰（T18）与系统通知降级（T27/T77）已接：气泡被常驻提醒占用或桌宠关闭到托盘时，待办/报时/节日/抽签改道桌面通知并留痕。
- 报时/节日/抽签语音走 `VoiceChannel` 的 DSH TTS 主链 + 本地 edge 兜底（沿用 M3a/M3b-2），未按「所属档」单独绑定 TTS（C++ 版尚无档绑定概念）。
- 抽签气泡用换行展示详版（与旧 Python `divination.card_lines` 同源同格式，〔签等〕标题 + 四句签诗 + 解签）；抽签期间重入被拒绝，跨天自动解锁。
- 农历/节气查表范围 1900–2100，越界返回无效/空（不崩）；节日表不含感恩节、小年（与旧 Python `festival/data.py` 一致）。
- 主动唤醒取件的 `enabled` 判定完全依赖插件返回；插件未启动/DSH 未启用时保持 60 秒慢轮询（DSH 未启用时不发请求）。
- 真实桌面听感、右键/托盘手动入口、真实插件主动唤醒取件待用户真机确认。

### M3c-2 已知限制

- **进程内内存**：每次识别在栈上重建三模型会话并在结束后析构（`DisableCpuMemArena()` + 1–2 线程 + 关自旋），尽力归还内存，但 ONNXRuntime 进程内分配不保证 RSS 回到识别前（旧 Python 子进程可完全归还）；未做常驻会话优化。
- 每次识别重新加载三模型（百毫秒级），首次识屏有加载开销；`--self-test` 全量 385 ms 含一次 `probe` 加载。
- 多屏虚拟桌面拼接与 HDR 抓帧已由 T97 / M4-T15 实现（`ScreenCaptureAll` + `platform/win/HdrCapture`）；Win32 DXGI 覆盖全屏独占窗口仍属平台限制。
- 框选覆盖层与动作条已接（T17/T20/T77）：提取文字/翻译/问问肥鱼/复制图像/取消 + 上次选区记忆，OCR 结果可复制原文并「继续提问…」；T78 起结果框为非模态可拖动可缩放浮层（选区下方定位、不抢焦点、全局 Esc 关闭），与旧版一致。
- 模型目录：开发期靠从可执行文件向上查找仓库 `resources/rapidocr_models`；打包已随包携带模型并逐行校验 SHA256。
- 识屏回复不进对话窗（红线 6）；未连 DSH 显式提示先到设置页启用。
- 真实桌面「看看屏幕 / 截图提问」、物理热键与右键/托盘点击待用户真机确认。

### M3b-2 已知限制

- 本地 edge 兜底走 `QNetworkProxy::NoProxy` 强制直连（绕系统代理；旧 Python 版踩过本机代理导致全部失败的坑）；机器需要能直连公网 `speech.platform.bing.com`。
- 现役旧 Python 已无 403 校时重试，C++ 同口径；本机时钟偏差过大时令牌会被拒，表现为「本地 edge 语音合成失败：被服务拒绝（403）」，需手动校时。
- 单次合成看门狗 12 秒、最多重试 2 次 + 1 次默认音色回落（累计最多 6 次尝试）；长文本按 4096 字节切分逐片连接，片数多时耗时线性增加。
- 音色列表内置 36 项兜底，M4-T77 起后台刷新微软在线音色表（TTL 6h），所选音色被下架时改用默认音色并给出中文提示。

### M4-T105 工程收尾 / 真机验收清单（第四轮差距 C17）

第四轮差距审计 A1–A6、B6–B11、C12–C16 已由 M4-T94–T104 全部落地；C17 属目标机实跑验收，本机不能替代，故分「本机已核」与「待真机」如实登记，不伪造验收结论。本轮为收尾核查，不 bump 版本（与既有排查 / 验收轮次口径一致）。

**本机已核（2026-12-26，4.4.192 / 0.15.92）**

- 全量编译 `cmake --build cpp/build --config Release --parallel` 全绿；12 套 QtTest **291 passed / 0 failed / 4 skipped**（143/9/12/12/13/18/12/15/27/9/11/10，用 `-o <file>` 取结果）。
- 部署目录真实平台自检：`unset QT_QPA_PLATFORM && ./cpp/build/deploy/dsh-pet-desktop-cpp.exe --data-dir <tmp> --self-test` **124 PASS / OK**（离屏变量会让部署自检以 rc=127/0xC0000409 异常退出，真实平台运行即正常）。
- 跨平台静态核查：Windows 专有头 / API 全部由 `#ifdef Q_OS_WIN` 包裹（`AppController.cpp`、`PackLock.cpp`，`platform/win/` 由 CMake 按平台选择）；`PackLock` 的 POSIX `flock` 分支齐备；`CMakeLists.txt` 源文件清单 167/167 与磁盘 `.cpp` 一一对应；版本锚点 `pet/__init__.py` 4.4.192、`cpp/CMakeLists.txt` 0.15.92、生成头 `ClientVersion.h`、`test_core.cpp` 版本断言 0.15.92、`AGENTS.md`、`cpp/README.md` 全一致；本轮新增核心文件无 `TODO` / `FIXME` / `qDebug` 残留。

**待真机验收（需目标环境，勿标已完成）**

1. macOS（含 Apple Silicon）：手动触发 `.github/workflows/cpp-build-platforms.yml`（`source_ref` 填 main SHA），再按 `QT_QPA_PLATFORM=offscreen python3 cpp/scripts/package_posix.py --platform macos --qt-bin "$QT_ROOT_DIR/bin" --skip-appimage` 编译、打包并跑部署自检；Linux 用同一 workflow 的 `ubuntu-22.04` 矩阵项。
2. Windows UAC：管理员权限游戏 / 进程的 Raw Input 与低级键盘钩子热键、`run_elevated` 提权路径。
3. 在线角色包真下载：`PacksPanel` 整包下载、缺分件修复重下、磁盘空间预检、并发目录锁、装完删压缩包、`PET_PACK_DIR` 覆盖与本地 zip 安装（需真实在线清单源与网络）。
4. Inno 一键更新：`cpp/packaging/dsh-pet-desktop-cpp.iss` 安装 / 覆盖更新 / 卸载清理 / 安装前停进程（需真实安装器环境）。
5. OBS / 直播姬捕获：主窗 + 气泡 + 快速对话 + 头顶透明余量的捕获观感，以及多屏混合 DPI / HDR 下的 `captureAllScreens` 拼接效果。
6. 多 Agent 真联动：DSH + pet-suite 桥接的真实事件、审批排队、动作链与模型失败提醒。

**保留的已知限制**：多屏混合 DPI / HDR 仅在物理像素几何上拼接、未做逐屏独立色彩校正；离线依赖阻断策略下未激活模块设置行通过功能卡重定向而非就地编辑；托盘 `aboutToShow` 真实 `QSystemTrayIcon` 交互无法自动化覆盖；macOS Dock 菜单的原生注册需在 macOS 目标机编译验证。

## 约束

- **旧 Python 版不入 git**：本地 `python/`（含 `pet/`、`tests/`、Python 脚本与打包配置）仅作对照与参考；本仓库只提交 `cpp/` 主线及共享 `assets/` / `docs/` / 打包配置 / `integrations/`（Agent 联动桥接插件）/ `resources/`（OCR 模型）/ `scripts/ledger_index.py`。
- 平台专属代码一律收敛到 `src/platform/`，核心保持可跨平台（Linux/macOS 后续出包）。
- 新增第三方二进制/库需同步 `THIRD_PARTY_NOTICES.md` 与打包脚本。
- 涉及行为 / 兼容性的改动按桌宠仓纪律记入 `docs/fork-deltas-archive.md`（R32 起追加）并跑 `scripts/ledger_index.py`。
