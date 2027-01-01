# Third-Party Software Notices and Information

This project includes third-party software and assets subject to their respective licenses.

> **适用范围（2027-01-01，M4-T160 校准）**：本仓主线是 `cpp/`（C++ / Qt 6，产品名
> `dsh-pet-desktop-cpp`）。旧版 Python 桌宠已于 2026-12-30（R87）迁出 git（仅本地
> `python/` 保留），Android 客户端同轮从仓库删除；本仓不构建、也不分发它们的产物。
> 下文各节标明适用对象：
>
> - **随 C++ 包分发**：第 0、1、2、5（内置语录）、6（OCR 模型）、7、9、10、11 节；
> - **仅说明数据来源或旧版沿革**（对应组件不在本仓、不随本仓分发）：第 3 节的运行期依赖、
>   第 4 节的旧版文件路径、第 6 节末尾的 Python 依赖、第 8 节。
>
> **C++ 包的分发口径**：部署目录（Windows 安装目录 `{localappdata}\Programs\dsh-pet-desktop-cpp`
> / Linux tar.gz 包根 / macOS `.app/Contents/Resources/`）由 `cpp/scripts/package_windows.py`
> 与 `package_posix.py` 放入：项目自身的 `LICENSE.txt`（AGPL-3.0 全文）与 `NOTICE`、本文件、
> `FFmpeg-LICENSE.txt`、`ONNXRuntime-LICENSE.txt`、`ONNXRuntime-ThirdPartyNotices.txt`、
> `Qt-LICENSE-LGPLv3.txt`、`Qt-LICENSE-GPLv3.txt`，以及模型目录自带的
> `resources/rapidocr_models/{LICENSE.txt, MODEL_LICENSES.md, NOTICE.md}`。
> 打包脚本对上述项目声明缺任一即中止，不静默出包。

## 0. Original Work — dsh-pet-indesktop（MIT）

- **Original work**: dsh-pet-indesktop（v4.4.0）；本项目基于原作作品用 C++ 重构（见 `UPSTREAM.md`）
- **License**: MIT License，Copyright (c) 2026 Merzlin（全文见下）
- **说明**（v4.4.82 起）：本项目的衍生部分自 v4.4.82 起按
  **AGPL-3.0-or-later** 发布（见仓根 `LICENSE` / `NOTICE`）；原作代码的 MIT 版权与
  许可声明按其要求保留并随分发，不因再许可而失效。
- **分发**：本文件与仓根 `LICENSE`、`NOTICE` 随 C++ 桌面三端包分发（落点见文首
  「C++ 包的分发口径」）。旧 Python 包（`_internal/`）与 APK 的分发口径随 R87 作废。

```text
MIT License

Copyright (c) 2026 Merzlin

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

---

## 1. DeepSeek Balance Whale Widget Sound Assets

- **Files**:
  - `assets/sounds/duck/Ya1.mp3`
  - `assets/sounds/duck/Ya2.mp3`
- **Origin / Source Repository**: [MeteorNOX/DeepSeek-Balance-Whale-Widget](https://github.com/MeteorNOX/DeepSeek-Balance-Whale-Widget)
- **License**: MIT License（正文见本节末尾）
- **分发方式**（2026-10-17 起）：这两个文件随桌面产物一起分发，**本节连同下面的 MIT
  正文也随之分发**——C++ 包由 `package_windows.py::step_assets`（`package_posix.py` 复用）
  整目录拷入 `assets/sounds/`，部署目录根有本文件。把 mp3 打进包、把声明留在源码
  仓库，不构成「许可正文随复制件分发」。（旧 Python 包落 `_internal/THIRD_PARTY_NOTICES.md`、
  APK 落资产根，两者已随 R87 停止分发。）

### MIT License Text

```text
MIT License

Copyright (c) 2025 MeteorNOX

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

---

## 2. Character Animation Assets（深深 / 小鲸鱼 webm 素材）

- **Files**: `assets/characters/**`（640×360 / 24fps / VP9-alpha 透明 webm）
- **Origin / Source Repository**: [PC2005-cloud/dsh-pet](https://github.com/PC2005-cloud/dsh-pet)（动作素材做法与素材来源；本项目经整理搬运）
- **Notes**: 角色 OC「溟月」出自画师上善无形，素材由社区成员整理制作。
  此类同人素材按 CC BY-NC-SA 类条款发布，**仅限个人非商业使用**，
  使用须保留署名与来源，不得用于任何商业/盈利场景。

---

## 3. lunar-python（农历与 24 节气换算——C++ 主线只用它生成的查表数据）

- **Package**: [`lunar-python`](https://pypi.org/project/lunar-python/)（import 名 `lunar_python`）
- **Author**: 6tail
- **License**: MIT License
- **C++ 主线**：运行期**不依赖** `lunar-python`，也不含任何 Python。`cpp/src/core/FestivalCalendar.*`
  的公历 ↔ 农历与节气换算是查表实现，`cpp/src/core/FestivalTables.h` 里的 1900–2100 年
  数据**由 `lunar-python` 一次性生成**（纯事实数据，运行期零依赖）。此处保留来源与许可以示署名。
- **为何选它**（沿用旧版决定）：流传更广的 `lunardate` / `zhdate` 均为 **GPL-3.0-or-later**
  （同源于 1988 年 Fung F. Lee / Ricky Yeung 的 GPLv2 `lunar` 项目），本项目自 v4.4.82 起
  按 AGPL-3.0-or-later 发布，GPL 系依赖会带入额外兼容性约束，故沿用 MIT 的 `lunar-python`，
  **不引入** GPL 系替代品。
- **仅旧 Python 版**（本地 `python/`，不在本仓）：`pet/festival/calendar.py` 运行期直接
  import `lunar_python`（MIT、纯 Python、无数据文件、无传递依赖）。

---

## 4. 节日提醒内置文案（古诗词 / 公有领域引文）

`cpp/src/core/ProactiveData.cpp` 的 `kFestivalCn`（161 条）与 `kFestivalWest`（40 条）内置的
文案**全部取自公有领域作品**，不含任何受版权保护的影视、电子游戏台词或现代歌词。两库是旧版
`pet/festival/quotes_cn.py`（199 条）/ `quotes_west.py`（48 条，仅本地 `python/`，不在本仓）
的子集（M4-T160 逐条核对），收录范围说明沿用旧版口径：

- **中文库**：中国古典诗词与经典古籍 —《诗经》、汉魏乐府与陶渊明、唐诗（杜甫、白居易、杜牧、
  韩愈、刘禹锡、王维、孟浩然、柳宗元、李商隐等）、宋词宋诗（苏轼、陆游、辛弃疾、欧阳修、
  李清照、范成大、杨万里等）、《论语》《孟子》《史记》，以及流传广泛的节气农谚。作者最晚
  止于清代（纳兰性德、林则徐 1842 年句），著作权保护期早已届满。
- **西文库**：莎士比亚、弥尔顿、培根、奥斯汀、济慈、雪莱、狄更斯、爱伦·坡、惠特曼、狄金森、
  朗费罗、丁尼生、C. 罗塞蒂、霍普金斯、卡罗尔、马克·吐温、伊丽莎白·巴雷特·布朗宁、
  安妮·布拉德斯特里特、乔治·赫伯特、华盛顿·欧文、惠蒂尔，以及 **KJV 圣经**（1611）。除 Kipling
  （d.1936，所引 "Mother o' Mine" 首发 1891，早于美国 1929 年公有领域分界线）外全部作者
  逝世逾 70 年；最晚发表年份为 1918。
- **注意（地域差异）**：KJV 圣经在美国属公有领域，但在英国由 Crown letters patent
  长期管理。若日后在英国分发，建议就此加一句说明。
- 用户仍可在设置页的「自定义中文/西文文案」中自行增补文案（**追加**到内置库之后；
  C++ 配置键 `festival_custom_quotes_*`）。

---

## 5. ⚠️ 节日提醒内置的受版权内容（电影 / 电子游戏 / 流行歌曲）

> **重要披露**：本节所列内容**受版权保护**，与第 4 节的公有领域文案性质不同。
> 维护者已知情并决定内置（随 C++ 包分发）。这些内容以**短句引用**形式收录，不含完整
> 对白段落；但"内置进分发的软件产物"比单纯的评论引用更强，若你计划再分发或在其他
> 法域发布，请自行评估。

C++ 主线在 `cpp/src/core/ProactiveData.cpp` 内置三张按节日组织的表，`cpp/src/core/Festival.cpp`
取词时与第 4 节的公有领域库合并。三张表的条目全部来自旧版三个库（仅本地 `python/`，不在本仓）
的子集（M4-T160 逐条核对）：

### 5.1 电影台词 — `kFestivalMovie`（27 条 / 25 部）

| 影片 | 条数 |
|---|---|
| Casablanca (1942) | 1 |
| Roman Holiday (1953) | 1 |
| Pride & Prejudice (2005) | 1 |
| La La Land (2016) | 1 |
| Forrest Gump (1994) | 1 |
| The Truman Show (1998) | 2 |
| The Wizard of Oz (1939) | 1 |
| The Shawshank Redemption (1994) | 1 |
| Finding Nemo (2003) | 1 |
| Life Is Beautiful (1997) | 1 |
| Cinema Paradiso (1988) | 1 |
| Lady Bird (2017) | 1 |
| Coco (2017) | 1 |
| The Godfather (1972) | 1 |
| The Lion King (1994) | 1 |
| Field of Dreams (1989) | 1 |
| Interstellar (2014) | 1 |
| Beetlejuice (1988) | 1 |
| The Nightmare Before Christmas (1993) | 1 |
| Edward Scissorhands (1990) | 1 |
| Love Actually (2003) | 1 |
| Elf (2003) | 1 |
| Home Alone (1990) | 2 |
| The Polar Express (2004) | 1 |
| Miracle on 34th Street (1947) | 1 |

### 5.2 电子游戏台词 — `kFestivalGame`（16 条 / 14 部）

| 作品 | 条数 |
|---|---|
| Elden Ring (2022) | 2 |
| God of War (2018) | 1 |
| Dark Souls (2011) | 1 |
| The Last of Us (2013) | 2 |
| Portal 2 (2011) | 1 |
| The Elder Scrolls V: Skyrim (2011) | 1 |
| BioShock (2007) | 1 |
| Assassin's Creed (2007) | 1 |
| Mass Effect 2 (2010) | 1 |
| Death Stranding (2019) | 1 |
| Hollow Knight (2017) | 1 |
| Red Dead Redemption 2 (2018) | 1 |
| Call of Duty 4: Modern Warfare (2007) | 1 |
| Battlefield 1 (2016) | 1 |

> 游戏库**有意不覆盖全部西方节日**：游戏里"广为流传 + 氛围确实契合某节日"的交集
> 远小于电影，宁可缺项也不硬塞弱相关句子。缺口由第 4 节公有领域库、5.1 电影库与
> 5.3 歌曲库覆盖。

### 5.3 流行歌曲歌词 — `kFestivalSong`（8 条）

| 歌曲 | 词曲作者 | 年份 | 条数 |
|---|---|---|---|
| White Christmas | Irving Berlin | 1942 | 1 |
| Let It Snow! Let It Snow! Let It Snow! | Sammy Cahn & Jule Styne | 1945 | 1 |
| The Christmas Song | Mel Tormé & Robert Wells | 1945 | 1 |
| Rudolph the Red-Nosed Reindeer | Johnny Marks | 1949 | 1 |
| Rockin' Around the Christmas Tree | Johnny Marks | 1958 | 1 |
| Santa Claus Is Comin' to Town | J. Fred Coots & Haven Gillespie | 1934 | 1 |
| Winter Wonderland | Felix Bernard & Richard B. Smith | 1934 | 1 |
| Last Christmas | George Michael | 1984 | 1 |

> 本库**只覆盖平安夜与圣诞节**：圣诞歌曲是流行音乐里唯一与节日强绑定、且名句密度
> 足够高的一类；其它节日无同等质量素材，故不硬凑。

### 5.4 如何剥离这些内容（得到「纯公有领域」版本）

C++ 主线：三张表是独立数据，取词处只有 `cpp/src/core/Festival.cpp` 一处——

```cpp
pool << data::festivalQuotesWest(festival.id) << data::festivalQuotesMovie(festival.id)
     << data::festivalQuotesGame(festival.id) << data::festivalQuotesSong(festival.id);
```

1. 删掉 `ProactiveData.cpp` 里的 `kFestivalMovie` / `kFestivalGame` / `kFestivalSong` 三张表，
   以及 `ProactiveData.h` / `ProactiveData.cpp` 里对应的 `festivalQuotesMovie` / `festivalQuotesGame` /
   `festivalQuotesSong` 三个函数（三者可**任意组合删除**）；
2. 去掉 `Festival.cpp` 取词处对应的调用——其余逻辑不用改，西方节日自动回退到第 4 节的
   公有领域库与用户自定义文案。

`cpp/tests` 里没有断言这三张表存在的用例（M4-T160 核对）；删后重跑
`python cpp/scripts/verify_all.py` 确认通过即可。

旧 Python 版（仅本地 `python/`）的做法：三个受版权模块是物理隔离的独立文件，`pet/festival.py`
用 `try/except ImportError` 导入，删文件即自动降级，`tests/test_festival.py` 里
`test_pop_culture_libraries_are_present_and_non_empty` 断言需一并调整。

---

## 6. 本地 OCR（快速识屏：PP-OCR 模型 + ONNXRuntime）

- **随包模型 Files**（`resources/rapidocr_models/`，共 30.3 MiB / 31.7 MB，
  31,772,168 字节——下表逐项相加所得，2026-10-13 实测；其中三个 `.onnx` 占
  31,749,509 字节；M4-T160 复核：仓内五个带摘要的文件与下表逐字节一致，`.gitattributes`
  把本目录设为不做行尾转换）：

  | 文件 | 字节 | sha256 |
  | --- | --- | --- |
  | `PP-OCRv6_det_small.onnx`（文本检测） | 9,929,594 | `090f04abcd9d9a7498bc4ebf677e4cb9bdce1fe4197ddb7e529f1ef44e1ff94f` |
  | `PP-OCRv6_rec_small.onnx`（文本识别） | 21,234,383 | `6f327246b50388f3c176ae304bd95767ea6dc0c9ae92153ef8cbe210b3c14884` |
  | `ch_ppocr_mobile_v2.0_cls_mobile.onnx`（方向分类） | 585,532 | `e47acedf663230f8863ff1ab0e64dd2d82b838fceb5957146dab185a89d6215c` |
  | `LICENSE.txt`（Apache-2.0 全文） | 11,422 | `3e0af25fdd06aa9586ae97adb00ea927ebe5a3805ac77d2d3a81ce5f55693333` |
  | `MODEL_LICENSES.md`（上游模型许可与出处声明） | 8,398 | `c5fd0e8603d3df743355b546121e6fe0f4ef8ff455c5a85c1681fd3ae520e153` |
  | `NOTICE.md`（本目录的出处/许可说明） | 2,839 | 由本项目编写 |

- **Origin / Source**：三个 `.onnx` 逐字节取自 PyPI 上 `rapidocr` wheel 自带的
  `rapidocr/models/`（取出时 wheel 版本 3.10.0）；上游权重来自 PaddleOCR 官方模型
  （`PP-OCRv6_small_det` / `PP-OCRv6_small_rec` 与旧版 `ch_ppocr_mobile_v2.0_cls`），
  由 RapidOCR 转换为 ONNX 后按 Apache-2.0 分发。摘要与上游 `MODEL_LICENSES.md` 第 6 节
  登记值逐项一致。
- **License**: **Apache License 2.0**（模型与应用同许可）。权重的版权归
  **Baidu 和/或相应的 PaddleOCR 权利人**；RapidOCR 不主张上游权重所有权。
  `LICENSE.txt` 与 `MODEL_LICENSES.md` 是 `rapidocr` wheel 内同名文件的
  **逐字拷贝，未改动**，随模型一起进包（打包脚本整目录拷贝）。
  Apache-2.0 §4 要求的"给接收者一份许可证"由 `LICENSE.txt` 满足；
  §4(c)/(d) 的署名与上游声明由 `MODEL_LICENSES.md` 原文满足；§4(b) 的"改动声明"
  不适用——我们没有修改模型文件（原样拷贝，文件名与字节都未变），
  上游对"转换后产物"建议的声明文本随 `NOTICE.md` 一并附上。
- **Used by**: C++ 主线 `cpp/src/core/OcrService.*`（进程内 ONNXRuntime C++ 推理，同样
  本地离线；模型文件与字符表内嵌方式与旧版完全相同，见第 10 节），调用方是
  `cpp/src/app/AppController.cpp`（「看看屏幕 / 截图提问」）与 `cpp/src/main.cpp` 的
  `--self-test` 探测。旧 Python 版（仅本地 `python/`）：`pet/screen_capture/ocr.py`、
  `pet/screen_capture/actions.py`。
  **隐私边界：识别全程在本机内存里完成，不联网、不落盘**——模型与字符表都在
  包里（字符表内嵌在识别模型的 ONNX 元数据里，没有额外的字典文件被下载）；
  模型目录由 `DSH_PET_OCR_MODEL_DIR` 或 exe 旁 `resources/rapidocr_models` 解析，
  加载路径上不存在下载分支，缺件只报「请重新安装」类人话错误。
- **校验**：入库时按「文件名 + sha256」核对（上表）。C++ 打包期由
  `cpp/scripts/package_windows.py::step_models`（`package_posix.py` 复用）把关：模型目录
  整目录拷入、必须恰好 3 个 `.onnx`、生成 `SHA256SUMS` 后逐行回读复核，任一不符即中止
  打包。它校验的是「拷贝件与拷贝源一致」，不与上表摘要比对；运行期不做摘要校验
  （每次启动多读 31 MB 只为一件入库时已做过的核对）。
- **不在本仓库的**：推理引擎二进制（ONNXRuntime，见第 10 节）与一切 Python 包。

### 仅旧 Python 版的运行时依赖（不在本仓，不随本仓分发）

旧版经 PyInstaller 把下列 Python 包打进 `_internal/`，许可名取自各发行包自带的 LICENSE
文件：[`rapidocr`](https://pypi.org/project/rapidocr/)（Apache-2.0）、
[`onnxruntime`](https://pypi.org/project/onnxruntime/)（MIT）、
[`numpy`](https://pypi.org/project/numpy/)（BSD-3-Clause）、
[`omegaconf`](https://pypi.org/project/omegaconf/)（BSD-3-Clause），以及 `rapidocr` 的传递
依赖 `opencv-python` / `opencv-python-headless`（Apache-2.0）、`shapely`（BSD-3-Clause，
其二进制发行捆绑 **GEOS，LGPLv2.1**）、`pyclipper` / `six` / `PyYAML` / `colorlog`（MIT）、
`tqdm`（MPL-2.0 AND MIT）、`requests`（Apache-2.0）；各自的许可与版权声明随 wheel 的
`dist-info/licenses/`。C++ 主线不依赖其中任何一项。

## 7. DeepSeek 鲸鱼标识（识屏加载动画：ds_whale.png）

- **File**：`assets/chat/ds_whale.png`（512×512 透明 PNG，由本项目用 QtSvg 渲染生成）。
- **Origin / Source**：形状路径取自 simple-icons 仓库的 `icons/deepseek.svg`
  （https://github.com/simple-icons/simple-icons ，**CC0 1.0**）；颜色为本项目
  按界面 accent 令牌施加的蓝紫渐变（#3563EA → #6A5CFF）。
- **License / 权利口径**：simple-icons 的图标路径数据按 CC0 分发；**"DeepSeek"
  名称与鲸鱼标识的商标权归深度求索（DeepSeek）所有**——本项目是其桌面宠物衍生
  作品，按品牌本意作指示性使用（不代表官方出品/背书）。

## 8. Android 客户端与构建工具（不在本仓）

本仓**不含** Android 客户端：它已于 2026-12-30（R87）从仓库删除，本仓不构建、不分发
APK，也没有它的源码（`android/`、`scripts/export_android_assets.py` 均不在本仓）。以下
信息只说明迁出前那版客户端（Android 0.2.x）的许可沿革，对现在的发布物不适用：

- Kotlin 及 kotlinx.coroutines：JetBrains 与贡献者，Apache-2.0。
  https://github.com/JetBrains/kotlin ，https://github.com/Kotlin/kotlinx.coroutines 。
- AndroidX / Jetpack Compose / Material Components：Android Open Source Project
  与贡献者，Apache-2.0，https://android.googlesource.com/platform/frameworks/support/ 。
- Gradle Wrapper：Gradle Inc. 与贡献者，Apache-2.0，仅作为构建工具。
  https://github.com/gradle/gradle 。Wrapper JAR 与分发 ZIP 按官方摘要校验。
- 旧 APK 资产里同时分发本文件与 `android/NOTICE.txt`，Apache-2.0 全文见
  `android/LICENSE-APACHE-2.0.txt`；手机使用的 WebP 动画与图标由第 2 节角色素材派生，
  继续保留其署名和个人非商业使用限制。
  迁出前的工具与验收说明已不在本仓（原 `docs/ANDROID.md`，2027-01-02 删除）。

## 9. C++ 重构版随包运行库：FFmpeg（LGPL，M1 起）

- **适用范围**：`cpp/` C++ 重构版（`cpp/build/deploy` 与三端安装包）。旧 Python 版用
  `imageio-ffmpeg` 自带的可执行文件（仅本地 `python/`），不在此节。
- **两种构建**（CMake 与打包脚本按 `PET_FFMPEG_ROOT` 实际指向自动选择许可文件，随包统一
  命名为 `FFmpeg-LICENSE.txt`）：

  | 构建 | 来源 | 许可 | 随包 DLL |
  | --- | --- | --- | --- |
  | 裁剪版（默认，M4-T9-2） | 本机用 MSYS2 UCRT64 工具链白名单自建（`F:/ffmpeg/8.1/trimmed-shared`，流程见 `cpp/README.md`「裁剪构建」） | **LGPL-2.1-or-later**（`FFmpeg-COPYING.LGPLv2.1`） | `avcodec-62.dll`、`avformat-62.dll`、`avutil-60.dll`、`swscale-9.dll`、`swresample-6.dll` + `libvpx-1.dll`、`libwinpthread-1.dll`（共约 8 MB） |
  | 完整版（回退） | BtbN/FFmpeg-Builds `ffmpeg-n8.1-latest-win64-lgpl-shared-8.1.zip`（本机实测 `n8.1.4-43-gfc652537fd-20261222`，含 `libvpx v1.17.0` / `libvpx-vp9` 解码器） | **LGPL-3.0-or-later**（`--enable-version3`，`LICENSE.txt`） | 上述五件套（约 126 MB） |

- **用途**：动态链接，仅用于解码角色 webm 动画的 VP9+alpha 轨道（裁剪版只编入 matroska
  demux、libvpx_vp9 解码、mp3/wav 与 swscale/swresample，其余全禁）；库未修改。
  项目自身为 AGPL-3.0-or-later，与 LGPL 动态链接兼容。许可全文随部署目录
  `FFmpeg-LICENSE.txt`（源码与许可见 https://ffmpeg.org/ ）。
- **为何不用 QtMultimedia 内置 FFmpeg**：Qt 6.12.1 自带精简 `avcodec-63.dll` 不含 libvpx，
  且 `QMediaPlayer`/`QVideoSink` 实测丢失 VP9 alpha（角落像素 alpha=1），无法绘制透明桌宠。
- **libvpx**（仅裁剪版随包的 `libvpx-1.dll`，MSYS2 包 `mingw-w64-ucrt-x86_64-libvpx`，
  **BSD-3-Clause**）：库未修改。许可全文如下（取自
  https://github.com/webmproject/libvpx 的 `LICENSE`），随本文件分发以满足
  BSD 二进制分发须附版权声明与许可条件的要求：

```text
Copyright (c) 2010, The WebM Project authors. All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:

  * Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.

  * Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in
    the documentation and/or other materials provided with the
    distribution.

  * Neither the name of Google, nor the WebM Project, nor the names
    of its contributors may be used to endorse or promote products
    derived from this software without specific prior written
    permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

- **winpthreads**（仅裁剪版随包的 `libwinpthread-1.dll`，MSYS2 包
  `mingw-w64-ucrt-x86_64-libwinpthread`，mingw-w64 项目的 MIT 式许可，其中一部分派生自
  Lockless Inc. 的 POSIX Threads for Windows，BSD 式）：库未修改。`COPYING` 全文如下
  （取自该 MSYS2 包内 `share/licenses/winpthreads/COPYING`），随本文件分发：

```text
Copyright (c) 2011 mingw-w64 project

Permission is hereby granted, free of charge, to any person obtaining a
copy of this software and associated documentation files (the "Software"),
to deal in the Software without restriction, including without limitation
the rights to use, copy, modify, merge, publish, distribute, sublicense,
and/or sell copies of the Software, and to permit persons to whom the
Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
DEALINGS IN THE SOFTWARE.


/*
 * Parts of this library are derived by:
 *
 * Posix Threads library for Microsoft Windows
 *
 * Use at own risk, there is no implied warranty to this code.
 * It uses undocumented features of Microsoft Windows that can change
 * at any time in the future.
 *
 * (C) 2010 Lockless Inc.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without modification,
 * are permitted provided that the following conditions are met:
 *
 *
 *  * Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 *  * Redistributions in binary form must reproduce the above copyright notice,
 *    this list of conditions and the following disclaimer in the documentation
 *    and/or other materials provided with the distribution.
 *  * Neither the name of Lockless Inc. nor the names of its contributors may be
 *    used to endorse or promote products derived from this software without
 *    specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AN
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT,
 * INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
 * BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
 * LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE
 * OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED
 * OF THE POSSIBILITY OF SUCH DAMAGE.
 */
```

## 10. C++ 重构版随包运行库：ONNXRuntime（MIT，M3c-2 起）

- **适用范围**：`cpp/` C++ 重构版（`cpp/build/deploy` 与三端安装包）。旧 Python 版用
  PyPI `onnxruntime` wheel（仅本地 `python/`，见第 6 节末尾），不在此节。
- **组件**：`Microsoft.ML.OnnxRuntime 1.32.0`（win-x64 CPU-only 开发包，取自 NuGet `https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime/1.32.0/microsoft.ml.onnxruntime.1.32.0.nupkg`，184,391,411 字节；GitHub Release 直连极慢故改走 NuGet）。
- **随包文件**：`onnxruntime.dll`（20,602,168 字节）、`onnxruntime_providers_shared.dll`（21,816 字节）；部署目录另随 `ONNXRuntime-LICENSE.txt`（MIT 全文，逐字取自包内 `LICENSE`，1,094 字节）与 `ONNXRuntime-ThirdPartyNotices.txt`（包内 `ThirdPartyNotices.txt` 原文，341,120 字节 / 6,325 行，列出 Microsoft 随库分发的第三方组件声明）。
- **许可证**：**MIT**（Copyright (c) Microsoft Corporation）。许可全文随部署目录 `ONNXRuntime-LICENSE.txt`；第三方组件声明随 `ONNXRuntime-ThirdPartyNotices.txt`；本库未修改。
- **用途**：`cpp/src/core/OcrService.*` 的本地 OCR 推理（CPU-only；Det / Cls / Rec 三个 ONNX 会话，1–2 线程、关闭自旋与内存池 arena、禁 GPU）。模型文件仍是第 6 节那三个 `.onnx`（Apache-2.0，字符表内嵌在 rec 元数据里），C++ 版不依赖 Python / RapidOCR / OpenCV / NumPy。
- **隐私边界**：与旧 Python 版一致——识别全程在本机内存里完成，不联网、不落盘；加载路径上没有下载分支（模型目录由 `DSH_PET_OCR_MODEL_DIR` / exe 旁 `resources/rapidocr_models` 解析）。

## 11. C++ 重构版随包运行库：Qt 6（LGPL-3.0，M0 起；M4-T160 补声明与许可全文）

- **适用范围**：`cpp/` C++ 重构版（`cpp/build/deploy` 与三端安装包）。旧 Python 版经
  PySide6 wheel 自带的许可文件分发（仅本地 `python/`），不在此节。
- **组件**：**Qt 6.12.1 LTS 开源版**（The Qt Company Ltd. 与 Qt 项目贡献者；
  https://www.qt.io/ ，源码 https://code.qt.io/cgit/qt/ ，源码归档
  https://download.qt.io/official_releases/qt/6.12/6.12.1/submodules/ ）。工程链接
  `Qt6::Core / Gui / Widgets / Network / WebSockets / Sql`（另经 SVG 图标/图片插件带入
  `Qt6Svg`），运行库与插件由 `windeployqt` / `linuxdeploy` / `macdeployqt` 按 exe 依赖
  带入：Windows 实测 `Qt6Core.dll`、`Qt6Gui.dll`、`Qt6Widgets.dll`、`Qt6Network.dll`、
  `Qt6WebSockets.dll`、`Qt6Sql.dll`、`Qt6Svg.dll` 及 `platforms/`、`imageformats/`、
  `iconengines/`、`styles/`、`tls/`、`networkinformation/`、`sqldrivers/` 等插件；Linux 为
  `lib/` 下的 `libQt6*.so*` 与 `plugins/`；macOS 为 `Qt6*.framework`。
- **许可证**：Qt 6 开源版按 **LGPL-3.0-only** 或 **GPL-2.0-or-later**（或商业许可）提供；
  本项目按 **LGPL-3.0** 使用——以共享库方式动态链接、库未修改。LGPL-3.0 全文与它所
  补充的 GPL-3.0 全文都随部署目录分发：`Qt-LICENSE-LGPLv3.txt`、`Qt-LICENSE-GPLv3.txt`
  （取自 https://www.gnu.org/licenses/ ，入仓于 `cpp/packaging/`；`windeployqt` 与 aqt
  解压的 Qt 安装前缀都不附带许可文本，所以不由部署工具自动带入）。本文件即是
  「本程序使用了 Qt 6 库，该库及其使用受 LGPL-3.0 约束」的显著声明。
- **对应源码**：随包的是未修改的 Qt 官方二进制，对应源码即上述 Qt 6.12.1 公开源码包。
  Qt 库内含的第三方组件（zlib、libpng、HarfBuzz、FreeType、PCRE2、SQLite 等）各自的
  许可与版权声明见 Qt 源码树各模块的 `LICENSES/` 目录（Qt 6.12 安装包的 `sbom/` 目录
  另附各模块 SPDX 清单）。
- **替换库**：Qt 运行库是独立文件，用户可换成接口兼容的其它 Qt 6 构建——Windows 与
  主程序同目录；Linux tar.gz 的 `run.sh` 以 `LD_LIBRARY_PATH` 优先加载包内 `lib/`；
  macOS `.app` 的 `Contents/Frameworks/`。
