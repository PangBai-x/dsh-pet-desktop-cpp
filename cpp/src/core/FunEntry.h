#pragma once

#include <QString>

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

/// 旧全局默认图池 / 头像（属 dafeiyu 专属，不再跨角色共享）。
QString legacyGlobalPoolPath(const QString &assetsRoot);
QString legacyGlobalAvatarPath(const QString &assetsRoot);

/// 按角色解析气泡配图 / 彩蛋图片目录（R79）：用户显式自定义的非默认目录仍尊重，
/// 否则只取当前角色包自己的图片目录（用户包 → 内置角色 artwork/images →
/// dafeiyu 专属 big_blue_fat_fish → 该角色 pack_previews 单图），
/// 绝不让其它角色回落到 dafeiyu 的图池。找不到返回空串。
QString characterImageDir(const QString &value, const QString &assetsRoot,
                          const QString &userDataRoot, const QString &characterId);

/// 按角色解析彩蛋入口头像（R79）：用户显式自定义的非默认头像仍尊重，
/// 否则取当前角色专属图片目录的首图 / 该角色预览图 / 全局 icon.ico，
/// 绝不让非 dafeiyu 角色使用 dafeiyu 的 ojingjing.jpg。
QString characterAvatarPath(const QString &value, const QString &assetsRoot,
                            const QString &userDataRoot, const QString &characterId);

}  // namespace funentry
}  // namespace pet
