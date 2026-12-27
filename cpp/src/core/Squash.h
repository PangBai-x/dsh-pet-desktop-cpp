#pragma once

#include <QRect>

namespace pet::squash {

/// 点击 Q 弹与弹弓回弹的帧绘制矩形（纯函数，移植自旧 Python
/// `pet/window.py::_squash_geometry` / `_slingshot_geometry`）。
/// 只算矩形，不改窗口几何；绘制与命中判定共用。

/// 点击 Q 弹：底中锚定，画面先变矮变宽再恢复（220ms）。
/// 参数保留旧版 window 与 frame 两套尺寸：正常态两者相同，头部透明余量
/// 场景由调用方传内容框尺寸并把结果平移回内容原点。
QRect clickSquashRect(int windowWidth, int windowHeight, int frameWidth, int frameHeight,
                      double progress);

/// 弹弓回弹：等价旧版 `_slingshot_geometry(base, QPoint(1, 0), amount, bounds)`。
/// 以 base 中心为锚点做各向异性形变，并把结果夹在 bounds 内（bounds 为空则
/// 不夹取）。在窗口局部坐标中给出绝对矩形，直接用于 drawImage。
QRect slingshotReboundRect(int baseX, int baseY, int baseWidth, int baseHeight,
                           double progress, int boundsX, int boundsY, int boundsWidth,
                           int boundsHeight);

}  // namespace pet::squash
