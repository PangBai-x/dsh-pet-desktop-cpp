#include "core/NodeRuntime.h"

#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include <algorithm>
#include <iterator>

namespace pet::noderuntime {

namespace {

const QStringList &posixAbsBinDirs() {
    static const QStringList dirs{
        QStringLiteral("/opt/homebrew/bin"),          // Apple Silicon Homebrew
        QStringLiteral("/usr/local/bin"),             // Intel Homebrew / 官方 pkg
        QStringLiteral("/usr/bin"),
        QStringLiteral("/home/linuxbrew/.linuxbrew/bin"),
    };
    return dirs;
}

const QStringList &posixHomeBinDirs() {
    static const QStringList dirs{
        QStringLiteral(".npm-global/bin"),
        QStringLiteral(".local/bin"),
        QStringLiteral(".volta/bin"),
        QStringLiteral(".bun/bin"),
        QStringLiteral(".yarn/bin"),
        QStringLiteral("Library/pnpm"),  // macOS pnpm 独立安装
        QStringLiteral(".local/share/pnpm"),
        QStringLiteral(".asdf/shims"),
    };
    return dirs;
}

struct WindowsEnvBinDir {
    const char *envName;
    const char *suffix;
};

const QList<WindowsEnvBinDir> &windowsEnvBinDirs() {
    static const QList<WindowsEnvBinDir> dirs{
        {"ProgramFiles", "nodejs"},
        {"ProgramFiles(x86)", "nodejs"},
        {"APPDATA", "npm"},
        {"LOCALAPPDATA", "pnpm"},
        {"LOCALAPPDATA", "Volta/bin"},
        {"LOCALAPPDATA", "Yarn/bin"},
        {"USERPROFILE", ".bun/bin"},
        {"USERPROFILE", "scoop/shims"},
        {"ProgramData", "scoop/shims"},
        {"ProgramData", "chocolatey/bin"},
    };
    return dirs;
}

const QList<WindowsEnvBinDir> &windowsNodeModulesDirs() {
    static const QList<WindowsEnvBinDir> dirs{
        {"APPDATA", "npm/node_modules"},
        {"LOCALAPPDATA", "pnpm/global/5/node_modules"},
        {"ProgramFiles", "nodejs/node_modules"},
        {"ProgramFiles(x86)", "nodejs/node_modules"},
        {"LOCALAPPDATA", "Yarn/Data/global/node_modules"},
        {"USERPROFILE", ".bun/install/global/node_modules"},
    };
    return dirs;
}

const QStringList &posixAbsNodeModules() {
    static const QStringList dirs{
        QStringLiteral("/usr/local/lib/node_modules"),
        QStringLiteral("/opt/homebrew/lib/node_modules"),
        QStringLiteral("/usr/lib/node_modules"),
        QStringLiteral("/home/linuxbrew/.linuxbrew/lib/node_modules"),
    };
    return dirs;
}

const QStringList &posixHomeNodeModules() {
    static const QStringList dirs{
        QStringLiteral(".local/lib/node_modules"),
        QStringLiteral(".npm-global/lib/node_modules"),
        QStringLiteral(".config/yarn/global/node_modules"),
        QStringLiteral(".bun/install/global/node_modules"),
    };
    return dirs;
}

const QStringList &managerEnvNames() {
    static const QStringList names{
        QStringLiteral("Path"),        QStringLiteral("NVM_HOME"),
        QStringLiteral("NVM_SYMLINK"), QStringLiteral("NVM_DIR"),
        QStringLiteral("PNPM_HOME"),   QStringLiteral("VOLTA_HOME"),
        QStringLiteral("FNM_DIR"),     QStringLiteral("BUN_INSTALL"),
        QStringLiteral("NODE_HOME"),   QStringLiteral("APPDATA"),
        QStringLiteral("LOCALAPPDATA"), QStringLiteral("USERPROFILE"),
        QStringLiteral("ProgramFiles"), QStringLiteral("ProgramFiles(x86)"),
        QStringLiteral("ProgramData"),
    };
    return names;
}

bool containsCaseInsensitive(const QHash<QString, QString> &env, const QString &name) {
    if (env.contains(name))
        return true;
    for (auto it = env.constBegin(); it != env.constEnd(); ++it) {
        if (it.key().compare(name, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

/// 合并环境变量：`overrides` 覆盖 `base`（Windows 变量名大小写不敏感）。
QHash<QString, QString> mergeEnv(const QHash<QString, QString> &base,
                                 const QHash<QString, QString> &overrides) {
    QHash<QString, QString> result;
    const auto put = [&result](const QString &key, const QString &value, bool overwrite) {
        if (overwrite) {
            for (auto it = result.begin(); it != result.end();) {
                if (it.key().compare(key, Qt::CaseInsensitive) == 0)
                    it = result.erase(it);
                else
                    ++it;
            }
            result.insert(key, value);
        } else if (!containsCaseInsensitive(result, key)) {
            result.insert(key, value);
        }
    };
    for (auto it = base.constBegin(); it != base.constEnd(); ++it)
        put(it.key(), it.value(), false);
    for (auto it = overrides.constBegin(); it != overrides.constEnd(); ++it)
        put(it.key(), it.value(), true);
    return result;
}

QStringList existingDirs(const QStringList &candidates) {
    QStringList result;
    QSet<QString> seen;
    for (const QString &raw : candidates) {
        const QString candidate = raw.trimmed();
        if (candidate.isEmpty())
            continue;
        if (!QFileInfo(candidate).isDir())
            continue;
        if (seen.contains(candidate))
            continue;
        seen.insert(candidate);
        result.append(candidate);
    }
    return result;
}

QStringList childDirs(const QString &parent) {
    QDir dir(parent);
    if (!dir.exists())
        return {};
    QStringList names = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    std::sort(names.begin(), names.end());
    QStringList out;
    for (const QString &name : names)
        out.append(dir.filePath(name));
    return out;
}

QStringList nvmRoots(const QHash<QString, QString> &env, const QString &home, bool windows) {
    QStringList roots;
    for (const char *name : windows ? std::initializer_list<const char *>{"NVM_HOME", "NVM_DIR"}
                                    : std::initializer_list<const char *>{"NVM_DIR"}) {
        const QString value = envGet(env, QString::fromLatin1(name)).trimmed();
        if (!value.isEmpty())
            roots.append(value);
    }
    if (windows) {
        const QString appData = envGet(env, QStringLiteral("APPDATA")).trimmed();
        if (!appData.isEmpty())
            roots.append(QDir(appData).filePath(QStringLiteral("nvm")));
    } else {
        roots.append(QDir(home).filePath(QStringLiteral(".nvm")));
        roots.append(QDir(home).filePath(QStringLiteral("nvm")));
    }
    QStringList unique;
    QSet<QString> seen;
    for (const QString &root : roots) {
        if (seen.contains(root))
            continue;
        seen.insert(root);
        unique.append(root);
    }
    return unique;
}

QString envRootOrDefault(const QHash<QString, QString> &env, const QString &name,
                         const QString &fallback) {
    const QString value = envGet(env, name).trimmed();
    if (!value.isEmpty() && QFileInfo(value).isDir())
        return value;
    return fallback;
}

QStringList versionManagerBinDirs(const QHash<QString, QString> &env, const QString &home,
                                  bool windows) {
    QStringList dirs;
    const QString nvmSymlink = envGet(env, QStringLiteral("NVM_SYMLINK")).trimmed();
    if (!nvmSymlink.isEmpty())
        dirs.append(nvmSymlink);

    if (windows) {
        for (const QString &root : nvmRoots(env, home, true)) {
            dirs.append(root);
            for (const QString &child : childDirs(root)) {
                if (QFileInfo(child).fileName().startsWith(QLatin1Char('v')))
                    dirs.append(child);
            }
        }
    } else {
        for (const QString &nvmRoot : nvmRoots(env, home, false)) {
            const QString versions = QDir(nvmRoot).filePath(QStringLiteral("versions/node"));
            for (const QString &version : childDirs(versions))
                dirs.append(QDir(version).filePath(QStringLiteral("bin")));
        }
    }

    const QString fnmDir = envGet(env, QStringLiteral("FNM_DIR")).trimmed();
    const QString fnmRoot = windows
                                ? (fnmDir.isEmpty()
                                       ? QDir(home).filePath(
                                             QStringLiteral("AppData/Roaming/fnm"))
                                       : fnmDir)
                                : envRootOrDefault(
                                      env, QStringLiteral("FNM_DIR"),
                                      QDir(home).filePath(QStringLiteral(".local/share/fnm")));
    for (const QString &version : childDirs(QDir(fnmRoot).filePath(
             QStringLiteral("node-versions")))) {
        const QString installation = QDir(version).filePath(QStringLiteral("installation"));
        dirs.append(QDir(installation).filePath(QStringLiteral("bin")));
        if (windows)
            dirs.append(installation);
    }

    const QString voltaHome = envGet(env, QStringLiteral("VOLTA_HOME")).trimmed();
    if (!voltaHome.isEmpty())
        dirs.append(QDir(voltaHome).filePath(QStringLiteral("bin")));
    const QString bunInstall = envGet(env, QStringLiteral("BUN_INSTALL")).trimmed();
    if (!bunInstall.isEmpty())
        dirs.append(QDir(bunInstall).filePath(QStringLiteral("bin")));
    const QString pnpmHome = envGet(env, QStringLiteral("PNPM_HOME")).trimmed();
    if (!pnpmHome.isEmpty())
        dirs.append(pnpmHome);
    return dirs;
}

}  // namespace

QString envGet(const QHash<QString, QString> &env, const QString &name) {
    const auto direct = env.constFind(name);
    if (direct != env.constEnd())
        return direct.value();
    for (auto it = env.constBegin(); it != env.constEnd(); ++it) {
        if (it.key().compare(name, Qt::CaseInsensitive) == 0)
            return it.value();
    }
    return {};
}

QString expandWindowsVars(const QString &value, const QHash<QString, QString> &env,
                          int maxPasses) {
    QString current = value;
    const QRegularExpression pattern(QStringLiteral("%([^%]+)%"));
    for (int pass = 0; pass < maxPasses; ++pass) {
        if (!current.contains(QLatin1Char('%')))
            break;
        QHash<QString, QString> lookup;
        for (auto it = env.constBegin(); it != env.constEnd(); ++it)
            lookup.insert(it.key().toLower(), it.value());
        QString expanded;
        int last = 0;
        auto matches = pattern.globalMatch(current);
        while (matches.hasNext()) {
            const QRegularExpressionMatch match = matches.next();
            expanded += current.mid(last, match.capturedStart() - last);
            const QString key = match.captured(1).toLower();
            const auto found = lookup.constFind(key);
            expanded += found != lookup.constEnd() ? found.value() : match.captured(0);
            last = match.capturedEnd();
        }
        expanded += current.mid(last);
        if (expanded == current)
            break;
        current = expanded;
    }
    return current;
}

QStringList splitPathEntries(const QString &value, const QHash<QString, QString> &env,
                             QChar separator) {
    QStringList entries;
    const QStringList raw = value.split(separator, Qt::KeepEmptyParts);
    for (const QString &item : raw) {
        const QString entry = expandWindowsVars(item, env).trimmed();
        if (!entry.isEmpty())
            entries.append(entry);
    }
    return entries;
}

QStringList dedupePathEntries(const QStringList &entries, bool caseInsensitive) {
    QStringList result;
    QSet<QString> seen;
    for (const QString &raw : entries) {
        const QString text = raw.trimmed();
        if (text.isEmpty())
            continue;
        const QString key = caseInsensitive ? text.toLower() : text;
        if (seen.contains(key))
            continue;
        seen.insert(key);
        result.append(text);
    }
    return result;
}

QStringList windowsExtraBinDirs(const QHash<QString, QString> &env, const QString &home) {
    QStringList candidates = versionManagerBinDirs(env, home, true);
    for (const WindowsEnvBinDir &entry : windowsEnvBinDirs()) {
        const QString base = envGet(env, QString::fromLatin1(entry.envName)).trimmed();
        if (!base.isEmpty())
            candidates.append(QDir(base).filePath(QString::fromLatin1(entry.suffix)));
    }
    return existingDirs(candidates);
}

QStringList posixExtraBinDirs(const QHash<QString, QString> &env, const QString &home) {
    QStringList candidates = posixAbsBinDirs();
    for (const QString &suffix : posixHomeBinDirs())
        candidates.append(QDir(home).filePath(suffix));
    candidates.append(versionManagerBinDirs(env, home, false));
    return existingDirs(candidates);
}

QStringList staticNodeModulesRoots(const QHash<QString, QString> &env, const QString &home,
                                   bool windows) {
    QStringList roots;
    if (windows) {
        for (const WindowsEnvBinDir &entry : windowsNodeModulesDirs()) {
            const QString base = envGet(env, QString::fromLatin1(entry.envName)).trimmed();
            if (!base.isEmpty())
                roots.append(QDir(base).filePath(QString::fromLatin1(entry.suffix)));
        }
        return roots;
    }
    roots = posixAbsNodeModules();
    for (const QString &suffix : posixHomeNodeModules())
        roots.append(QDir(home).filePath(suffix));
    return roots;
}

QStringList globalNodeModulesRoots(const QHash<QString, QString> &env, const QString &home,
                                   bool windows) {
    QStringList roots = staticNodeModulesRoots(env, home, windows);
    if (windows) {
        for (const QString &root : nvmRoots(env, home, true)) {
            for (const QString &version : childDirs(root)) {
                if (QFileInfo(version).fileName().startsWith(QLatin1Char('v')))
                    roots.append(QDir(version).filePath(QStringLiteral("node_modules")));
            }
        }
        const QString nvmSymlink = envGet(env, QStringLiteral("NVM_SYMLINK")).trimmed();
        if (!nvmSymlink.isEmpty())
            roots.append(QDir(nvmSymlink).filePath(QStringLiteral("node_modules")));
        const QString voltaRoot = envRootOrDefault(
            env, QStringLiteral("VOLTA_HOME"),
            QDir(home).filePath(QStringLiteral(".volta")));
        for (const QString &image : childDirs(
                 QDir(voltaRoot).filePath(QStringLiteral("tools/image/node")))) {
            roots.append(QDir(image).filePath(QStringLiteral("node_modules")));
        }
        const QString fnmDir = envGet(env, QStringLiteral("FNM_DIR")).trimmed();
        const QString fnmRoot = fnmDir.isEmpty()
                                    ? QDir(home).filePath(QStringLiteral("AppData/Roaming/fnm"))
                                    : fnmDir;
        for (const QString &version : childDirs(QDir(fnmRoot).filePath(
                 QStringLiteral("node-versions")))) {
            roots.append(QDir(version).filePath(QStringLiteral("installation/node_modules")));
        }
    } else {
        for (const QString &nvmRoot : nvmRoots(env, home, false)) {
            const QString versions = QDir(nvmRoot).filePath(QStringLiteral("versions/node"));
            for (const QString &version : childDirs(versions))
                roots.append(QDir(version).filePath(QStringLiteral("lib/node_modules")));
        }
        const QString voltaRoot = envRootOrDefault(
            env, QStringLiteral("VOLTA_HOME"),
            QDir(home).filePath(QStringLiteral(".volta")));
        for (const QString &image : childDirs(
                 QDir(voltaRoot).filePath(QStringLiteral("tools/image/node")))) {
            roots.append(QDir(image).filePath(QStringLiteral("lib/node_modules")));
        }
        const QString fnmRoot = envRootOrDefault(
            env, QStringLiteral("FNM_DIR"),
            QDir(home).filePath(QStringLiteral(".local/share/fnm")));
        for (const QString &version : childDirs(QDir(fnmRoot).filePath(
                 QStringLiteral("node-versions")))) {
            roots.append(QDir(version).filePath(
                QStringLiteral("installation/lib/node_modules")));
        }
        const QString bunRoot = envRootOrDefault(
            env, QStringLiteral("BUN_INSTALL"), QDir(home).filePath(QStringLiteral(".bun")));
        roots.append(QDir(bunRoot).filePath(QStringLiteral("install/global/node_modules")));
        for (const QString &store : childDirs(QDir(home).filePath(
                 QStringLiteral(".local/share/pnpm/global")))) {
            roots.append(QDir(store).filePath(QStringLiteral("node_modules")));
        }
    }
    return existingDirs(roots);
}

QStringList augmentedPathEntries(const QHash<QString, QString> &env, const QString &home,
                                 bool windows,
                                 const QHash<QString, QString> &registryEnv,
                                 const QStringList &registryPathEntries) {
    const QChar separator = windows ? QLatin1Char(';') : QLatin1Char(':');
    const QStringList processEntries =
        splitPathEntries(envGet(env, QStringLiteral("PATH")), env, separator);
    if (windows) {
        const QHash<QString, QString> merged = mergeEnv(registryEnv, env);
        QStringList registryExisting;
        for (const QString &entry : registryPathEntries) {
            if (QFileInfo(entry).isDir())
                registryExisting.append(entry);
        }
        QStringList entries = processEntries;
        entries.append(registryExisting);
        entries.append(windowsExtraBinDirs(merged, home));
        return dedupePathEntries(entries, true);
    }
    QStringList entries = posixExtraBinDirs(env, home);
    entries.append(processEntries);
    return dedupePathEntries(entries, false);
}

QString augmentedPathJoined(const QHash<QString, QString> &env, const QString &home,
                            bool windows,
                            const QHash<QString, QString> &registryEnv,
                            const QStringList &registryPathEntries) {
    const QChar separator = windows ? QLatin1Char(';') : QLatin1Char(':');
    return augmentedPathEntries(env, home, windows, registryEnv, registryPathEntries)
        .join(separator);
}

QHash<QString, QString> processEnv() {
    QHash<QString, QString> env;
    const QProcessEnvironment system = QProcessEnvironment::systemEnvironment();
    for (const QString &name : system.keys())
        env.insert(name, system.value(name));
    return env;
}

bool isWindows() {
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

QHash<QString, QString> windowsRegistryEnv() {
    QHash<QString, QString> values;
#ifdef Q_OS_WIN
    const QStringList wantedNames = managerEnvNames();
    QSet<QString> wanted;
    for (const QString &name : wantedNames)
        wanted.insert(name.toLower());
    const QHash<QString, QString> process = processEnv();

    struct KeySpec {
        HKEY hive;
        const wchar_t *subkey;
    };
    const KeySpec keys[]{
        {HKEY_CURRENT_USER, L"Environment"},
        {HKEY_LOCAL_MACHINE,
         L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"},
    };
    for (const KeySpec &spec : keys) {
        HKEY key = nullptr;
        if (RegOpenKeyExW(spec.hive, spec.subkey, 0, KEY_READ, &key) != ERROR_SUCCESS)
            continue;
        DWORD index = 0;
        while (true) {
            wchar_t nameBuf[16384] = {};
            DWORD nameLen = static_cast<DWORD>(std::size(nameBuf) - 1);
            wchar_t dataBuf[32768] = {};
            DWORD dataLen = static_cast<DWORD>((std::size(dataBuf) - 1) * sizeof(wchar_t));
            DWORD type = 0;
            const LONG rc = RegEnumValueW(key, index++, nameBuf, &nameLen, nullptr, &type,
                                          reinterpret_cast<LPBYTE>(dataBuf), &dataLen);
            if (rc == ERROR_NO_MORE_ITEMS)
                break;
            if (rc != ERROR_SUCCESS)
                break;
            if (type != REG_SZ && type != REG_EXPAND_SZ)
                continue;
            const QString name = QString::fromWCharArray(nameBuf, static_cast<int>(nameLen));
            if (!wanted.contains(name.toLower()))
                continue;
            dataBuf[dataLen / sizeof(wchar_t)] = 0;
            const QString value = QString::fromWCharArray(dataBuf).trimmed();
            if (value.isEmpty() || containsCaseInsensitive(values, name))
                continue;
            QHash<QString, QString> merged = mergeEnv(values, process);
            values.insert(name, expandWindowsVars(value, merged));
        }
        RegCloseKey(key);
    }
#else
    Q_UNUSED(values);
#endif
    return values;
}

QStringList windowsRegistryPathEntries() {
    const QHash<QString, QString> process = processEnv();
    const QHash<QString, QString> registry = windowsRegistryEnv();
    const QHash<QString, QString> merged = mergeEnv(registry, process);
    return splitPathEntries(envGet(registry, QStringLiteral("Path")), merged,
                            QLatin1Char(';'));
}

QStringList augmentedPathEntries() {
    const QHash<QString, QString> env = processEnv();
    const QString home = QDir::homePath();
    if (isWindows()) {
        const QHash<QString, QString> registry = windowsRegistryEnv();
        const QHash<QString, QString> merged = mergeEnv(registry, env);
        const QStringList registryEntries =
            splitPathEntries(envGet(registry, QStringLiteral("Path")), merged,
                             QLatin1Char(';'));
        return augmentedPathEntries(env, home, true, registry, registryEntries);
    }
    return augmentedPathEntries(env, home, false);
}

QString augmentedPath() {
    const QHash<QString, QString> env = processEnv();
    const QString home = QDir::homePath();
    if (isWindows()) {
        const QHash<QString, QString> registry = windowsRegistryEnv();
        const QHash<QString, QString> merged = mergeEnv(registry, env);
        const QStringList registryEntries =
            splitPathEntries(envGet(registry, QStringLiteral("Path")), merged,
                             QLatin1Char(';'));
        return augmentedPathJoined(env, home, true, registry, registryEntries);
    }
    return augmentedPathJoined(env, home, false);
}

}  // namespace pet::noderuntime
