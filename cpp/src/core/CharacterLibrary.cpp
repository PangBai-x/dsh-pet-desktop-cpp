#include "core/CharacterLibrary.h"

#include "core/CharacterPack.h"
#include "core/FrameseqProvision.h"
#include "core/CharacterRoots.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>
#include <limits>

namespace pet {

namespace {

/// 列出目录下可播放的动画片段（webm 透明视频 / GIF 动画，旧版 library.py 同口径）。
QList<CharacterClip> listWebm(const QDir &dir) {
    QList<CharacterClip> clips;
    if (!dir.exists())
        return clips;
    const QStringList files =
        dir.entryList(QStringList{QStringLiteral("*.webm"), QStringLiteral("*.gif")},
                      QDir::Files, QDir::Name);
    for (const QString &name : files) {
        const QString stem = QFileInfo(name).completeBaseName();
        clips.append(CharacterClip{stem, dir.filePath(name)});
    }
    return clips;
}

/// 递归收集目录下的全部动画片段（webm / gif；角色包自带的 `events/<事件>/` 可嵌套）。
QList<CharacterClip> listWebmRecursive(const QDir &dir) {
    QList<CharacterClip> clips;
    if (!dir.exists())
        return clips;
    const QFileInfoList entries =
        dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &info : entries) {
        if (info.isDir()) {
            clips += listWebmRecursive(QDir(info.absoluteFilePath()));
        } else if (info.suffix().compare(QLatin1String("webm"), Qt::CaseInsensitive) == 0
                   || info.suffix().compare(QLatin1String("gif"), Qt::CaseInsensitive) == 0) {
            clips.append(CharacterClip{info.completeBaseName(), info.absoluteFilePath()});
        }
    }
    return clips;
}

/// 片段名命中任一关键词（不分大小写）——旧版 `_keyword_match`。
bool nameMatches(const QString &name, const QStringList &keywords) {
    const QString lowered = name.toLower();
    for (const QString &keyword : keywords) {
        if (lowered.contains(keyword, Qt::CaseInsensitive))
            return true;
    }
    return false;
}

/// 读 `text_clips.json` 的 `no_mirror` 清单；缺文件 / 解析失败 / 类型不对都不改 ``out``。
void loadNoMirror(const QString &dir, QSet<QString> *out) {
    QFile file(QDir(dir).filePath(QStringLiteral("text_clips.json")));
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
        return;
    const QJsonValue names = doc.object().value(QStringLiteral("no_mirror"));
    if (!names.isArray())
        return;
    for (const QJsonValue &value : names.toArray()) {
        if (value.isString())
            out->insert(value.toString());
    }
}

/// 世代目录戳：`<stem>.g<12 hex>`（旧版 `stamp_from_name`；`.tmp` 等后缀拒收）。
QString genStampFromName(const QString &name) {
    const int infix = name.lastIndexOf(QStringLiteral(".g"));
    if (infix <= 0)
        return QString();
    const QString tail = name.mid(infix + 2);
    if (tail.size() != 12)
        return QString();
    for (const QChar ch : tail) {
        if (!ch.isDigit() && !(ch.toLower() >= QLatin1Char('a')
                               && ch.toLower() <= QLatin1Char('f')))
            return QString();
    }
    return tail.toLower();
}

/// 递归扫 frameseq 根：`{基础目录(不含源扩展名): [世代目录]}`；世代目录内部不再下钻。
void scanGenerationDirs(const QString &dirPath, QHash<QString, QStringList> *out) {
    const QDir dir(dirPath);
    const QFileInfoList subdirs =
        dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &sub : subdirs) {
        const QString name = sub.fileName();
        const QString stamp = genStampFromName(name);
        if (!stamp.isEmpty()) {
            const QString baseName = name.left(name.size() - 2 - 12);
            const QString baseKey = QDir::cleanPath(
                QDir(sub.absolutePath()).filePath(baseName));
            (*out)[baseKey].append(QDir::cleanPath(sub.absoluteFilePath()));
            continue;
        }
        scanGenerationDirs(sub.absoluteFilePath(), out);
    }
}

bool isSha256Hex(const QString &text) {
    if (text.size() != 64)
        return false;
    for (const QChar ch : text) {
        const QChar lower = ch.toLower();
        if (!lower.isDigit() && !(lower >= QLatin1Char('a') && lower <= QLatin1Char('f')))
            return false;
    }
    return true;
}

QString sha256File(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd()) {
        const QByteArray chunk = file.read(1 << 20);
        if (chunk.isEmpty() && file.error() != QFileDevice::NoError)
            return QString();
        hash.addData(chunk);
    }
    return QString::fromLatin1(hash.result().toHex());
}

QString readShaField(const QJsonObject &meta) {
    const QJsonValue value = meta.value(QStringLiteral("source_sha256"));
    return value.isString() ? value.toString().toLower() : QString();
}

int framesOnDisk(const QString &dir) {
    const QFileInfoList infos =
        QDir(dir).entryInfoList(QStringList{QStringLiteral("f_*.webp")}, QDir::Files, QDir::Name);
    return infos.size();
}

/// 解析 move_strides.json（旧版 `_load_move_sidecar` / `_move_stride_of` /
/// `_move_curve_of`）：数值项或 {"stride": 数值} 对象项均收；曲线需为 >=2 个数的
/// 列表、全部落在 [0,1]、单调不减、首 0 尾 1 才采纳（否则静默丢弃曲线）。
void loadMoveStrides(const QString &dir, QHash<QString, MoveMotion> *out) {
    QFile stridesFile(QDir(dir).filePath(QStringLiteral("move_strides.json")));
    if (!stridesFile.open(QIODevice::ReadOnly))
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(stridesFile.readAll());
    if (!doc.isObject())
        return;
    const QJsonObject obj = doc.object();
    for (auto it = obj.begin(); it != obj.end(); ++it) {
        const QJsonValue value = it.value();
        MoveMotion motion;
        bool hasValue = false;
        if (value.isDouble()) {
            // bool / string / array / null 都不符合数值项。
            motion.stridePx = value.toDouble();
            hasValue = true;
        } else if (value.isObject()) {
            const QJsonObject entry = value.toObject();
            const QJsonValue strideValue = entry.value(QStringLiteral("stride"));
            if (strideValue.isDouble()) {
                motion.stridePx = strideValue.toDouble();
                hasValue = true;
            }
            const QJsonValue curveValue = entry.value(QStringLiteral("curve"));
            if (curveValue.isArray()) {
                const QJsonArray arr = curveValue.toArray();
                QVector<double> curve;
                curve.reserve(arr.size());
                bool valid = arr.size() >= 2;
                for (const QJsonValue &v : arr) {
                    if (!v.isDouble()) {
                        valid = false;
                        break;
                    }
                    const double number = v.toDouble();
                    if (!std::isfinite(number)) {
                        valid = false;
                        break;
                    }
                    curve.append(number);
                }
                if (valid) {
                    if (curve.first() != 0.0 || curve.last() != 1.0)
                        valid = false;
                    for (int i = 0; valid && i < curve.size(); ++i) {
                        if (curve.at(i) < 0.0 || curve.at(i) > 1.0)
                            valid = false;
                        else if (i > 0 && curve.at(i) < curve.at(i - 1))
                            valid = false;
                    }
                }
                if (valid) {
                    motion.curve = curve;
                    hasValue = true;
                }
            }
        }
        if (!hasValue && motion.curve.isEmpty())
            continue;
        out->insert(it.key(), motion);
    }
}

QRect boxFromJson(const QJsonObject &obj, const QString &key) {
    const QJsonValue value = obj.value(key);
    if (!value.isArray())
        return QRect();
    const QJsonArray arr = value.toArray();
    if (arr.size() != 4)
        return QRect();
    for (const QJsonValue &v : arr) {
        if (!v.isDouble())
            return QRect();
    }
    const int x = arr.at(0).toInt();
    const int y = arr.at(1).toInt();
    const int w = arr.at(2).toInt() - x;
    const int h = arr.at(3).toInt() - y;
    if (w <= 0 || h <= 0)
        return QRect();
    return QRect(x, y, w, h);
}

}  // namespace

QString CharacterLibrary::canonicalId(const QString &id) {
    const QString trimmed = id.trimmed();
    if (trimmed == QLatin1String("shenshen"))
        return QStringLiteral("dafeiyu");
    return trimmed;
}

int CharacterLibrary::totalClipCount() const {
    return m_clicks.size() + m_turns.size() + m_moves.size() + m_random.size()
           + m_idles.size() + (m_drag.path.isEmpty() ? 0 : 1);
}

bool CharacterLibrary::load(const QString &assetsDir, const QString &characterId,
                            QString *error, const QString &userDataDir,
                            const QStringList &legacyRoots) {
    *this = CharacterLibrary();
    m_characterId = canonicalId(characterId);
    if (m_characterId.isEmpty())
        m_characterId = QStringLiteral("dafeiyu");
    if (assetsDir.isEmpty() && userDataDir.isEmpty() && legacyRoots.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("素材目录为空");
        return false;
    }
    // 角色根目录搜索顺序（M4-T93）：用户导入包（M4-T10-7）→ 旧版数据目录已装的角色 /
    // 角色包（只读发现）→ 内置素材库。用户目录与内置素材库保持原口径（包存在但不可
    // 采纳 = 失败关闭，不回退）；旧版根目录里的坏包 / 残缺素材不阻塞回退下一项（旧版
    // resolve_character_video_dir 的「外部失败回退内置」口径）。
    struct Root {
        QString charactersDir;
        bool legacy = false;
    };
    QList<Root> roots;
    if (!userDataDir.isEmpty())
        roots.append({QDir(userDataDir).filePath(QStringLiteral("characters")), false});
    for (const QString &legacyRoot : legacyRoots)
        roots.append({legacyRoot, true});
    if (!assetsDir.isEmpty())
        roots.append({QDir(assetsDir).filePath(QStringLiteral("characters")), false});

    const QStringList dirNames = charroots::characterDirNames(m_characterId);
    const QString keepId = m_characterId;
    const auto reset = [this, &keepId]() {
        *this = CharacterLibrary();
        m_characterId = keepId;
    };
    QString firstError;
    for (const Root &root : roots) {
        // 该根下该角色的目录：当前 id 在前、旧 id（shenshen）兜底（旧版 character_dir_names）。
        for (const QString &dirName : dirNames) {
            const QString base = QDir(root.charactersDir).filePath(dirName);
            if (!QDir(QDir(base).filePath(QStringLiteral("videos"))).exists()
                && !QFileInfo::exists(QDir(base).filePath(charpack::kActiveName)))
                continue;
            // M4-T45：无源帧序列包优先——按活动包指针（active.json）或包根 character.json
            // 发现；命中且通过 core 闭包/采纳闸门则走帧序列播放，否则回退传统 webm 树。
            QString packDir = charpack::activeVersionDir(base);
            if (packDir.isEmpty() && QFileInfo::exists(QDir(base).filePath(charpack::kIndexName)))
                packDir = base;
            if (!packDir.isEmpty()) {
                QString packError;
                if (loadFromPack(packDir, &packError))
                    return true;
                if (firstError.isEmpty())
                    firstError = packError;
                if (!root.legacy) {
                    // 索引存在但不可采纳：不回退 webm（失败关闭），如实报错。
                    if (error != nullptr)
                        *error = packError;
                    return false;
                }
                reset();  // 旧版根里的坏包：清掉半成品，继续下一项
                continue;
            }
            const QString videosDir = QDir(base).filePath(QStringLiteral("videos"));
            QString treeError;
            if (loadWebmTree(videosDir, &treeError))
                return true;
            if (firstError.isEmpty())
                firstError = treeError;
            if (!root.legacy) {
                if (error != nullptr)
                    *error = treeError;
                return false;
            }
            reset();
        }
    }
    if (error != nullptr) {
        *error = firstError.isEmpty()
                     ? QStringLiteral("角色 %1 的素材目录不存在").arg(m_characterId)
                     : firstError;
    }
    return false;
}

QStringList CharacterLibrary::discoverCharacterIds(const QString &assetsDir,
                                                   const QString &userDataDir,
                                                   const QStringList &legacyRoots) {
    QStringList roots;
    if (!assetsDir.isEmpty())
        roots.append(QDir(assetsDir).filePath(QStringLiteral("characters")));
    if (!userDataDir.isEmpty())
        roots.append(QDir(userDataDir).filePath(QStringLiteral("characters")));
    for (const QString &legacyRoot : legacyRoots)
        roots.append(legacyRoot);
    QStringList ids;
    QSet<QString> seen;
    for (const QString &root : roots) {
        const QDir charsDir(root);
        if (!charsDir.exists())
            continue;
        const QFileInfoList dirs =
            charsDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &dirInfo : dirs) {
            const QString id = canonicalId(dirInfo.fileName());
            if (id.isEmpty() || seen.contains(id))
                continue;
            if (!charroots::isUsableCharacterDir(dirInfo.absoluteFilePath()))
                continue;
            seen.insert(id);
            ids.append(id);
        }
    }
    return ids;
}

bool CharacterLibrary::loadWebmTree(const QString &videosDir, QString *error) {
    m_videosDir = videosDir;
    if (!QDir(m_videosDir).exists()) {
        if (error != nullptr)
            *error = QStringLiteral("角色视频目录不存在：%1").arg(m_videosDir);
        m_videosDir.clear();
        return false;
    }

    const QDir videos(m_videosDir);
    // manifest.json（可选）：显示名/配色/身体框 + 分类字段；先读它，
    // 与旧版 catalog.load_character_manifest 同序（videos/manifest.json →
    // 角色目录/manifest.json）。
    QJsonObject manifest;
    const QStringList manifestCandidates = {
        QDir(m_videosDir).filePath(QStringLiteral("manifest.json")),
        QDir(QDir(m_videosDir).absoluteFilePath(QStringLiteral("..")))
            .filePath(QStringLiteral("manifest.json"))};
    for (const QString &manifestPath : manifestCandidates) {
        QFile manifestFile(manifestPath);
        if (!manifestFile.exists() || !manifestFile.open(QIODevice::ReadOnly))
            continue;
        const QJsonDocument doc = QJsonDocument::fromJson(manifestFile.readAll());
        if (doc.isObject()) {
            manifest = doc.object();
            break;
        }
    }
    m_displayName = m_characterId;
    if (!manifest.isEmpty()) {
        const QString name = manifest.value(QStringLiteral("name")).toString().trimmed();
        if (!name.isEmpty())
            m_displayName = name;
        m_themeColor = manifest.value(QStringLiteral("theme_color")).toString().trimmed();
        m_bodyBox = boxFromJson(manifest, QStringLiteral("body_box"));
        m_headBox = boxFromJson(manifest, QStringLiteral("head_box"));
    }

    m_idles = listWebm(QDir(videos.filePath(QStringLiteral("idle"))));
    if (!m_idles.isEmpty())
        m_idle = m_idles.first();
    m_clicks = listWebm(QDir(videos.filePath(QStringLiteral("click"))));
    const QList<CharacterClip> drag = listWebm(QDir(videos.filePath(QStringLiteral("drag"))));
    if (!drag.isEmpty())
        m_drag = drag.first();
    m_turns = listWebm(QDir(videos.filePath(QStringLiteral("turn"))));
    m_moves = listWebm(QDir(videos.filePath(QStringLiteral("move"))));
    m_random = listWebm(QDir(videos.filePath(QStringLiteral("random"))));

    // 旧结构 idle_turn（待机 + 转向合并目录）：按关键词拆回待机 / 转向（旧版 build_categories）。
    const QList<CharacterClip> idleTurn =
        listWebm(QDir(videos.filePath(QStringLiteral("idle_turn"))));
    if (m_idles.isEmpty() && !idleTurn.isEmpty()) {
        QList<CharacterClip> candidates;
        for (const CharacterClip &clip : idleTurn) {
            if (nameMatches(clip.name, {QStringLiteral("待机"), QStringLiteral("idle"),
                                         QStringLiteral("呼吸")}))
                candidates.append(clip);
        }
        if (candidates.isEmpty())
            candidates.append(idleTurn.first());
        m_idles = candidates;
        m_idle = m_idles.first();
    }
    if (m_turns.isEmpty() && !idleTurn.isEmpty()) {
        for (const CharacterClip &clip : idleTurn) {
            if (nameMatches(clip.name,
                            {QStringLiteral("转向"), QStringLiteral("转身"),
                             QStringLiteral("东张西望"), QStringLiteral("turn"),
                             QStringLiteral("回头"), QStringLiteral("转")})) {
                m_turns.append(clip);
            }
        }
        if (m_turns.isEmpty() && idleTurn.size() > 1) {
            const QString idleName = m_idles.isEmpty() ? QString() : m_idles.first().name;
            for (const CharacterClip &clip : idleTurn) {
                if (clip.name != idleName) {
                    m_turns.append(clip);
                    break;
                }
            }
        }
    }

    // 全量片段（含扁平目录 root 文件与未知分类）：manifest 分类字段与关键词
    // 兜底都基于它解析（旧版 catalog.build_categories 的 `names` 口径）。
    const QList<CharacterClip> allClips = listWebmRecursive(videos);
    auto findClip = [&allClips](const QString &value) -> CharacterClip {
        const QString raw = value.trimmed();
        if (raw.isEmpty())
            return {};
        const QString stem = QFileInfo(raw).completeBaseName();
        for (const CharacterClip &clip : allClips) {
            if (clip.name == stem || clip.name == raw || clip.path == raw)
                return clip;
        }
        return {};
    };
    auto manifestClips = [&manifest, &findClip](const QString &key) {
        QList<CharacterClip> out;
        const QJsonValue value = manifest.value(key);
        QJsonArray array;
        if (value.isArray())
            array = value.toArray();
        else if (value.isString())
            array.append(value);
        for (const QJsonValue &item : array) {
            if (!item.isString())
                continue;
            const CharacterClip clip = findClip(item.toString());
            if (clip.path.isEmpty())
                continue;
            bool duplicate = false;
            for (const CharacterClip &existing : out) {
                if (existing.path == clip.path) {
                    duplicate = true;
                    break;
                }
            }
            if (!duplicate)
                out.append(clip);
        }
        return out;
    };
    // manifest 补充/覆盖（仅在目录分类为空时生效，旧版 build_categories 口径）。
    if (!manifest.isEmpty()) {
        if (m_idles.isEmpty()) {
            m_idles = manifestClips(QStringLiteral("idles"));
            if (m_idles.isEmpty()) {
                const CharacterClip one = findClip(manifest.value(QStringLiteral("idle")).toString());
                if (!one.path.isEmpty())
                    m_idles.append(one);
            }
        }
        if (m_turns.isEmpty()) {
            m_turns = manifestClips(QStringLiteral("turns"));
            if (m_turns.isEmpty()) {
                const CharacterClip one = findClip(manifest.value(QStringLiteral("turn")).toString());
                if (!one.path.isEmpty())
                    m_turns.append(one);
            }
        }
        if (m_moves.isEmpty())
            m_moves = manifestClips(QStringLiteral("moves"));
        if (m_clicks.isEmpty())
            m_clicks = manifestClips(QStringLiteral("clicks"));
        if (m_drag.path.isEmpty()) {
            const CharacterClip one = findClip(manifest.value(QStringLiteral("drag")).toString());
            if (!one.path.isEmpty())
                m_drag = one;
        }
    }
    // 关键词兜底（扁平目录自定义角色：文件名如「待机.webm / 点击回应.webm」）。
    auto firstMatching = [&allClips](const QStringList &keywords) -> CharacterClip {
        for (const CharacterClip &clip : allClips) {
            if (nameMatches(clip.name, keywords))
                return clip;
        }
        return {};
    };
    if (m_idles.isEmpty()) {
        const CharacterClip clip =
            firstMatching({QStringLiteral("待机"), QStringLiteral("idle"), QStringLiteral("呼吸")});
        if (!clip.path.isEmpty())
            m_idles.append(clip);
    }
    if (m_turns.isEmpty()) {
        const CharacterClip clip = firstMatching(
            {QStringLiteral("转向"), QStringLiteral("转身"), QStringLiteral("东张西望"),
             QStringLiteral("turn"), QStringLiteral("回头"), QStringLiteral("转")});
        if (!clip.path.isEmpty())
            m_turns.append(clip);
    }
    if (m_drag.path.isEmpty()) {
        const CharacterClip clip = firstMatching(
            {QStringLiteral("拖拽"), QStringLiteral("拖"), QStringLiteral("悬空"),
             QStringLiteral("drag"), QStringLiteral("抓")});
        if (!clip.path.isEmpty())
            m_drag = clip;
    }
    if (m_moves.isEmpty()) {
        for (const CharacterClip &clip : allClips) {
            if (nameMatches(clip.name,
                            {QStringLiteral("走"), QStringLiteral("跑"), QStringLiteral("移动"),
                             QStringLiteral("move"), QStringLiteral("walk"), QStringLiteral("run"),
                             QStringLiteral("踏步"), QStringLiteral("奔跑")}))
                m_moves.append(clip);
        }
    }
    if (m_clicks.isEmpty()) {
        for (const CharacterClip &clip : allClips) {
            if (nameMatches(clip.name,
                            {QStringLiteral("点击"), QStringLiteral("回应"),
                             QStringLiteral("click"), QStringLiteral("response")}))
                m_clicks.append(clip);
        }
    }
    // 安全回退：没有任何 idle 时取第一个动画，避免启动崩溃（旧版同口径）。
    if (m_idles.isEmpty() && !allClips.isEmpty())
        m_idles.append(allClips.first());
    if (m_idles.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("缺少待机动画：%1/idle").arg(m_videosDir);
        return false;
    }
    m_idle = m_idles.first();

    // 旧版 catalog.build_categories：random/ 与**未知分类目录**（含角色包自带的
    // events/*）都进随机动作池——按 videos 下一级目录名归类，目录内容递归收集。
    static const QSet<QString> knownCategories = {
        QStringLiteral("idle"),      QStringLiteral("idle_turn"),
        QStringLiteral("turn"),      QStringLiteral("move"),
        QStringLiteral("click"),     QStringLiteral("drag"),
        QStringLiteral("random")};
    const QFileInfoList subdirs =
        videos.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &sub : subdirs) {
        if (knownCategories.contains(sub.fileName().toLower()))
            continue;
        for (const CharacterClip &clip : listWebmRecursive(QDir(sub.absoluteFilePath())))
            appendRandom(clip);
    }
    // 扁平目录（文件直接放 videos/ 根）：未归入核心分类的进随机动作池。
    const QList<CharacterClip> rootClips = listWebm(videos);
    auto inCore = [this](const CharacterClip &clip) {
        if (clip.path == m_drag.path)
            return true;
        for (const auto *list : {&m_idles, &m_turns, &m_moves, &m_clicks}) {
            for (const CharacterClip &existing : *list) {
                if (existing.path == clip.path)
                    return true;
            }
        }
        return false;
    };
    for (const CharacterClip &clip : rootClips) {
        if (!inCore(clip))
            appendRandom(clip);
    }
    // 文件名含「原地」的移动素材只播姿态、不位移（用户反馈：原地动画带着窗口跑是 bug 观感）。
    demoteInPlaceMoves();
    adoptFrameseqGenerations();
    loadNoMirror(m_videosDir, &m_noMirror);

    // move_strides.json（可选）：每移动动画的步幅与圈内逐帧位移曲线。
    loadMoveStrides(m_videosDir, &m_moveMotions);
    return true;
}

void CharacterLibrary::adoptFrameseqGenerations() {
    // 传统 webm 树的内置/导入角色也能吃帧序列世代：目录约定与旧版
    // `frameseq_provision` / `library.rescan_frameseq` 完全一致：
    //   <videos 的父目录>/frameseq/<相对目录>/<stem>.g<源 sha256 前 12 位>/
    // 采纳闸门五项同时成立（缺一不可）：目录名带 12 位戳、meta.source_sha256 是
    // 当前源 webm 的完整 sha256、meta 戳与目录名前缀一致、meta.frames 正整数且
    // 等于磁盘 f_*.webp 数、meta.encoder == 当前档位串。任何一项不成立 = 回退
    // WebM 播放（绝不拿旧档/旧源缓存顶替）。先按目录名筛掉无世代的 clip，避免
    // 给没有缓存的素材白算源哈希。
    if (m_videosDir.isEmpty())
        return;
    const QDir videos(m_videosDir);
    const QString frameseqRoot =
        QDir::cleanPath(QDir(videos.absolutePath()).filePath(QStringLiteral("../frameseq")));
    if (!QDir(frameseqRoot).exists())
        return;
    QHash<QString, QStringList> generations;
    scanGenerationDirs(frameseqRoot, &generations);
    if (generations.isEmpty())
        return;

    const QHash<QString, QString> adopted = [&]() {
        QHash<QString, QString> result;
        QSet<QString> checked;
        const auto consider = [&](const QString &sourcePath) {
            if (sourcePath.isEmpty() || QFileInfo(sourcePath).isDir())
                return;
            const QString sourceAbs = QDir::cleanPath(QFileInfo(sourcePath).absoluteFilePath());
            if (checked.contains(sourceAbs))
                return;
            checked.insert(sourceAbs);
            const QString rel = videos.relativeFilePath(sourceAbs);
            const QFileInfo relInfo(rel);
            const QString relNoExt = relInfo.path() == QLatin1String(".")
                                         ? relInfo.completeBaseName()
                                         : QDir(relInfo.path()).filePath(relInfo.completeBaseName());
            const QString baseKey = QDir::cleanPath(QDir(frameseqRoot).filePath(relNoExt));
            const QStringList gens = generations.value(baseKey);
            if (gens.isEmpty())
                return;
            const QString digest = sha256File(sourceAbs);
            if (digest.isEmpty())
                return;
            const QString expectedDir = QDir::cleanPath(
                QDir(QFileInfo(baseKey).absolutePath())
                    .filePath(relInfo.completeBaseName() + QStringLiteral(".g")
                              + digest.left(12)));
            if (!gens.contains(expectedDir))
                return;
            QFile metaFile(QDir(expectedDir).filePath(QStringLiteral("meta.json")));
            if (!metaFile.open(QIODevice::ReadOnly))
                return;
            const QJsonDocument doc = QJsonDocument::fromJson(metaFile.readAll());
            if (!doc.isObject())
                return;
            const QJsonObject meta = doc.object();
            if (meta.value(QStringLiteral("encoder")).toString()
                != QStringLiteral("libwebp lossless (bgra straight, unblend-white-v6)"))
                return;
            const QString metaSha = readShaField(meta);
            if (!isSha256Hex(metaSha) || metaSha != digest)
                return;
            // 目录名戳必须与 meta 里的完整 sha 前缀一致（双保险）。
            if (!metaSha.startsWith(genStampFromName(QFileInfo(expectedDir).fileName())))
                return;
            const QJsonValue framesVal = meta.value(QStringLiteral("frames"));
            if (!framesVal.isDouble())
                return;
            const double framesDouble = framesVal.toDouble();
            if (!std::isfinite(framesDouble) || framesDouble < 1.0
                || std::floor(framesDouble) != framesDouble
                || framesDouble > static_cast<double>(std::numeric_limits<int>::max()))
                return;
            if (framesOnDisk(expectedDir) != static_cast<int>(framesDouble))
                return;
            result.insert(sourceAbs, expectedDir);
        };
        for (const CharacterClip &clip : m_idles)
            consider(clip.path);
        for (const CharacterClip &clip : m_clicks)
            consider(clip.path);
        consider(m_drag.path);
        for (const CharacterClip &clip : m_turns)
            consider(clip.path);
        for (const CharacterClip &clip : m_moves)
            consider(clip.path);
        for (const CharacterClip &clip : m_random)
            consider(clip.path);
        return result;
    }();
    // 重扫（R66）：旧映射先清空，失效世代不能继续留在 sequencePath。
    const auto clearSeq = [](QList<CharacterClip> &clips) {
        for (CharacterClip &clip : clips)
            clip.sequencePath.clear();
    };
    clearSeq(m_idles);
    clearSeq(m_clicks);
    clearSeq(m_turns);
    clearSeq(m_moves);
    clearSeq(m_random);
    m_idle.sequencePath.clear();
    if (!m_drag.path.isEmpty())
        m_drag.sequencePath.clear();
    if (adopted.isEmpty()) {
        if (!m_idles.isEmpty())
            m_idle = m_idles.first();
        return;
    }
    frameseqprov::protectGenerations(adopted.values());
    // 保留源路径（缩略图/自检/ webm 回退仍认它），只附加 sequencePath；播放层
    // 通过 playbackPath()/playbackPathFor() 选帧序列目录。
    const auto apply = [&adopted](QList<CharacterClip> &clips) {
        for (CharacterClip &clip : clips) {
            const QString key = QDir::cleanPath(QFileInfo(clip.path).absoluteFilePath());
            const auto it = adopted.constFind(key);
            if (it != adopted.constEnd())
                clip.sequencePath = it.value();
        }
    };
    apply(m_idles);
    if (!m_idles.isEmpty())
        m_idle = m_idles.first();
    apply(m_clicks);
    if (!m_drag.path.isEmpty()) {
        const QString key = QDir::cleanPath(QFileInfo(m_drag.path).absoluteFilePath());
        const auto it = adopted.constFind(key);
        if (it != adopted.constEnd())
            m_drag.sequencePath = it.value();
    }
    apply(m_turns);
    apply(m_moves);
    apply(m_random);
}

void CharacterLibrary::rescanFrameseq()
{
    adoptFrameseqGenerations();
}

QString CharacterLibrary::playbackPathFor(const QString &sourcePath) const {
    if (sourcePath.isEmpty())
        return sourcePath;
    for (const CharacterClip &clip : m_idles) {
        if (clip.path == sourcePath)
            return clip.playbackPath();
    }
    for (const CharacterClip &clip : m_clicks) {
        if (clip.path == sourcePath)
            return clip.playbackPath();
    }
    if (m_drag.path == sourcePath)
        return m_drag.playbackPath();
    for (const CharacterClip &clip : m_turns) {
        if (clip.path == sourcePath)
            return clip.playbackPath();
    }
    for (const CharacterClip &clip : m_moves) {
        if (clip.path == sourcePath)
            return clip.playbackPath();
    }
    for (const CharacterClip &clip : m_random) {
        if (clip.path == sourcePath)
            return clip.playbackPath();
    }
    return sourcePath;
}

bool CharacterLibrary::loadFromPack(const QString &packDir, QString *error) {
    charpack::CharacterIndex index;
    QString indexError;
    if (!charpack::loadIndex(packDir, &index, &indexError)) {
        if (error != nullptr)
            *error = indexError.isEmpty()
                         ? QStringLiteral("角色包没有 character.json：%1").arg(packDir)
                         : indexError;
        return false;
    }
    // core 闭包闸门：只认可玩性闭环的包（点击/拖拽/走路等不缺）。
    const QStringList gaps = charpack::coreGaps(packDir, index);
    if (!gaps.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("角色包 core 不闭环：%1").arg(gaps.join(QStringLiteral("、")));
        return false;
    }
    m_videosDir = packDir;
    m_displayName = index.name.isEmpty() ? m_characterId : index.name;
    // 逐 clip 过采纳闸门（失败关闭：坏段不进候选池，留 warning 不掀翻整库）。
    const QDir packRoot(packDir);
    for (const charpack::ClipEntry &entry : index.clips) {
        const QString clipDir = packRoot.filePath(entry.dir);
        QFile metaFile(QDir(clipDir).filePath(QStringLiteral("meta.json")));
        QJsonObject meta;
        if (metaFile.open(QIODevice::ReadOnly)) {
            QJsonParseError parseError;
            const QJsonDocument doc = QJsonDocument::fromJson(metaFile.readAll(), &parseError);
            if (parseError.error == QJsonParseError::NoError && doc.isObject())
                meta = doc.object();
        }
        QStringList frames;
        const QFileInfoList infos = QDir(clipDir).entryInfoList(
            QStringList{QStringLiteral("f_*.webp")}, QDir::Files, QDir::Name);
        for (const QFileInfo &info : infos)
            frames.append(info.fileName());
        frames.sort();
        const auto accepted = charpack::admissible(
            entry, meta, frames, charpack::kEncoderDesc,
            index.fps, index.canvasW, index.canvasH);
        if (!accepted.first) {
            qWarning().noquote() << "角色包 clip 未通过采纳闸门：" << entry.name << accepted.second;
            continue;
        }
        const CharacterClip clip{entry.name, clipDir};
        if (entry.category == QLatin1String("idle")) {
            m_idles.append(clip);
            if (m_idle.path.isEmpty())
                m_idle = clip;
        } else if (entry.category == QLatin1String("click")) {
            m_clicks.append(clip);
        } else if (entry.category == QLatin1String("drag")) {
            if (m_drag.path.isEmpty())
                m_drag = clip;
        } else if (entry.category == QLatin1String("turn")) {
            m_turns.append(clip);
        } else if (entry.category == QLatin1String("move")) {
            m_moves.append(clip);
        } else if (entry.category == QLatin1String("random")) {
            m_random.append(clip);
        } else {
            // 索引里的未知分类（角色包自带的 events/*）：旧版口径进随机动作池。
            appendRandom(clip);
        }
    }
    if (m_idle.path.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("角色包缺少采纳通过的待机动画：%1").arg(packDir);
        return false;
    }
    demoteInPlaceMoves();
    loadPackSidecars(packDir);
    return true;
}

void CharacterLibrary::loadPackSidecars(const QString &packDir) {
    // manifest.json（可选）：主题色、身体/头部框。
    QFile manifestFile(QDir(packDir).filePath(QStringLiteral("manifest.json")));
    if (manifestFile.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(manifestFile.readAll());
        if (doc.isObject()) {
            const QJsonObject obj = doc.object();
            const QString name = obj.value(QStringLiteral("name")).toString().trimmed();
            if (!name.isEmpty())
                m_displayName = name;
            m_themeColor = obj.value(QStringLiteral("theme_color")).toString().trimmed();
            m_bodyBox = boxFromJson(obj, QStringLiteral("body_box"));
            m_headBox = boxFromJson(obj, QStringLiteral("head_box"));
        }
    }
    // move_strides.json（可选）：步幅与圈内位移曲线。
    loadMoveStrides(packDir, &m_moveMotions);
    loadNoMirror(packDir, &m_noMirror);
}

void CharacterLibrary::appendRandom(const CharacterClip &clip) {
    for (const CharacterClip &existing : m_random) {
        if (existing.name == clip.name)
            return;
    }
    m_random.append(clip);
}

void CharacterLibrary::demoteInPlaceMoves() {
    for (int i = m_moves.size() - 1; i >= 0; --i) {
        if (!m_moves.at(i).name.contains(QStringLiteral("原地")))
            continue;
        appendRandom(m_moves.at(i));
        m_moves.removeAt(i);
    }
}

double CharacterLibrary::moveStride(const QString &clipName) const {
    const auto it = m_moveMotions.constFind(clipName);
    if (it != m_moveMotions.constEnd() && it.value().stridePx > 0.0)
        return it.value().stridePx;
    return 120.0;
}

QVector<double> CharacterLibrary::moveCurve(const QString &clipName) const {
    const auto it = m_moveMotions.constFind(clipName);
    if (it != m_moveMotions.constEnd())
        return it.value().curve;
    return QVector<double>();
}

QString CharacterLibrary::manifestDisplayName(const QString &assetsDir,
                                               const QString &userDataDir,
                                               const QString &characterId,
                                               const QStringList &legacyRoots) {
    const QString cid = canonicalId(characterId);
    if (cid.isEmpty())
        return QString();
    auto readName = [](const QString &path) -> QString {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return QString();
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        if (!doc.isObject())
            return QString();
        return doc.object().value(QStringLiteral("name")).toString().trimmed();
    };
    // 名称展示只看 active.json 指向的文件夹，不要求索引/帧完全可播（避免坏包连名字都丢）。
    auto activeFolder = [](const QString &base) -> QString {
        QFile pointer(QDir(base).filePath(charpack::kActiveName));
        if (!pointer.open(QIODevice::ReadOnly))
            return QString();
        const QJsonDocument doc = QJsonDocument::fromJson(pointer.readAll());
        if (!doc.isObject())
            return QString();
        const QString use = doc.object().value(QStringLiteral("use")).toString().trimmed();
        if (use.isEmpty() || use == QLatin1String(".") || use == QLatin1String("..")
            || use.contains(QLatin1Char('/')) || use.contains(QLatin1Char('\\')))
            return QString();
        return QDir(base).filePath(use);
    };
    QStringList roots;
    if (!userDataDir.isEmpty())
        roots.append(QDir(userDataDir).filePath(QStringLiteral("characters")));
    roots.append(legacyRoots);
    if (!assetsDir.isEmpty())
        roots.append(QDir(assetsDir).filePath(QStringLiteral("characters")));
    for (const QString &root : roots) {
        for (const QString &dirName : charroots::characterDirNames(cid)) {
            const QDir base(QDir(root).filePath(dirName));
            const QString packDir = activeFolder(base.absolutePath());
            if (!packDir.isEmpty()) {
                const QString name = readName(QDir(packDir).filePath(QStringLiteral("manifest.json")));
                if (!name.isEmpty())
                    return name;
            }
            const QString videosName = readName(
                QDir(base.filePath(QStringLiteral("videos"))).filePath(QStringLiteral("manifest.json")));
            if (!videosName.isEmpty())
                return videosName;
            const QString rootName = readName(base.filePath(QStringLiteral("manifest.json")));
            if (!rootName.isEmpty())
                return rootName;
        }
    }
    return QString();
}

}  // namespace pet
