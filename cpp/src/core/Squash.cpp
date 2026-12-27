#include "core/Squash.h"

#include "core/Physics.h"

#include <QtGlobal>

#include <algorithm>
#include <cmath>

namespace pet::squash {

namespace {

int pyRound(double value) {
    // 旧版在 Python 里用 round()（银行家舍入）；nearbyint 按当前舍入模式
    // 默认就是 ties-to-even，与 Python 口径一致。
    return static_cast<int>(std::nearbyint(value));
}

int clampToBounds(int value, int low, int high) {
    return std::min(std::max(value, low), std::max(low, high));
}

}  // namespace

QRect clickSquashRect(int windowWidth, int windowHeight, int frameWidth, int frameHeight,
                      double progress) {
    progress = qBound(0.0, progress, 1.0);
    const double pulse = std::sin(3.14159265358979323846 * progress);
    const double sy = 1.0 - 0.15 * pulse;
    const double sx = 1.0 + 0.10 * pulse;
    const int width = std::max(1, pyRound(frameWidth * sx));
    const int height = std::max(1, pyRound(frameHeight * sy));
    const int x = pyRound((windowWidth - width) / 2.0);
    const int y = windowHeight - height;
    return QRect(x, y, width, height);
}

QRect slingshotReboundRect(int baseX, int baseY, int baseWidth, int baseHeight,
                           double progress, int boundsX, int boundsY, int boundsWidth,
                           int boundsHeight) {
    progress = qBound(0.0, progress, 1.0);
    // 旧版回弹固定传 pull=QPoint(1, 0)：只挤压/拉伸 YX 轴，保持中心锚定。
    const physics::SlingshotDeformation def =
        physics::slingshotDeformation(1.0, 0.0, progress);
    double widthScale = def.sx;
    double heightScale = def.sy;
    const bool hasBounds = boundsWidth > 0 && boundsHeight > 0;
    if (hasBounds) {
        widthScale =
            std::min(widthScale, boundsWidth / static_cast<double>(std::max(1, baseWidth)));
        heightScale =
            std::min(heightScale, boundsHeight / static_cast<double>(std::max(1, baseHeight)));
    }
    const int width = std::max(1, pyRound(baseWidth * widthScale));
    const int height = std::max(1, pyRound(baseHeight * heightScale));
    // 复刻 QRect::center() 的整数中心与 `width // 2` 偏移。
    const int centerX = baseX + (baseWidth - 1) / 2;
    const int centerY = baseY + (baseHeight - 1) / 2;
    int x = centerX - width / 2;
    int y = centerY - height / 2;
    if (hasBounds) {
        x = clampToBounds(x, boundsX, boundsX + boundsWidth - width);
        y = clampToBounds(y, boundsY, boundsY + boundsHeight - height);
    }
    return QRect(x, y, width, height);
}

}  // namespace pet::squash
