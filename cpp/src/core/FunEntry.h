#pragma once

#include <QString>
#include <QStringList>

namespace pet {
namespace funentry {

/// 内置彩蛋头像文件（`<assetsDir>/big_blue_fat_fish/ojingjing.jpg`）。
QString builtinAvatarPath(const QString &assetsDir);

/// 解析彩蛋素材路径（M4-T29，旧版 `fun_image_popup.resolve_fun_asset`）：
/// - 空 → fallback；
/// - 绝对路径：存在则原样，缺失回退 fallback；
/// - 相对路径：先按 `<assetsDir>/<value>` 找，再按仓库根（assetsDir 的上一级，
///   兼容旧版存成 `assets/...` 的相对值）找，都不存在回退 fallback。
QString resolveFunAsset(const QString &value, const QString &assetsRoot,
                        const QString &fallback);

/// 趣味弹窗图片目录（旧版 `popup_image_paths` 口径）：空/失效回退内置彩蛋池
/// `big_blue_fat_fish`；相对路径按上面的规则解析；失败后再按目录 basename
/// 尝试内置 assets 根下同名目录。
QString resolveImageDir(const QString &value, const QString &assetsRoot);

/// 旧全局默认图池 / 头像（big_blue_fat_fish，属 dafeiyu 系角色）。
QString legacyGlobalPoolPath(const QString &assetsRoot);
QString legacyGlobalAvatarPath(const QString &assetsRoot);

/// 角色配图池文件夹名（assets 根下，R80 文件夹分类）：
/// - dafeiyu / dafeiyu-2.0.0 …（dafeiyu 系，含旧别名 shenshen）→ `big_blue_fat_fish`
/// - xiaoke / xiaoke-* …（xiaoke 系）→ `xiaoke`
/// - 其它未指定角色 → `other`
/// `General` 是共用池（所有角色可用），不在这里返回。
QString characterPoolName(const QString &characterId);
/// 角色族名（头像预览 `pack_previews/<族名>.png` 用）：dafeiyu / xiaoke / 规范角色 id。
QString characterFamilyName(const QString &characterId);
/// 角色配图池目录（`<assetsRoot>/<池名>`）。
QString characterPoolDir(const QString &assetsRoot, const QString &characterId);
/// 共用池目录（`<assetsRoot>/General`，所有角色可用，默认「互动-图片目录」）。
QString generalPoolDir(const QString &assetsRoot);
/// 兜底池目录（`<assetsRoot>/other`，未指定角色用）。
QString otherPoolDir(const QString &assetsRoot);

/// 按角色解析配图目录列表（R80）：
/// - 显式自定义的非默认目录：只返回该目录（存在时），失效返回空（纯文本，不回落）；
/// - 默认值（空 / General / 旧默认 big_blue_fat_fish）：角色专属池（有图时）+
///   General 共用池（有图时）；两者都没图时回落 other（有图时）。
/// 没有任何可用目录返回空列表。
QStringList characterImageDirs(const QString &value, const QString &assetsRoot,
                               const QString &characterId);

/// 单目录版本（趣图弹窗 / 兼容调用）：取 characterImageDirs 的首个；空 = 无可用图片。
QString characterImageDir(const QString &value, const QString &assetsRoot,
                          const QString &characterId);

/// 按角色解析彩蛋入口头像（R80）：用户显式自定义的非默认头像仍尊重；
/// dafeiyu 系保持 `big_blue_fat_fish/ojingjing.jpg` 观感；其余角色取角色配图目录首图
/// → `pack_previews/<族名>.png` → 全局 `icon.ico`，绝不让其它角色借用 dafeiyu 头像。
QString characterAvatarPath(const QString &value, const QString &assetsRoot,
                            const QString &characterId);

}  // namespace funentry
}  // namespace pet
