#include "ui/SettingsSectionGuide.h"

#include <QLabel>

namespace pet::settingsguide {

namespace {

// 分区标题 → 一句人话。顺序 = 设置窗里的分区顺序；新增带标题的分区必须在这里补一行
// （test_core 的 settingsSectionGuide 守着：带标题却没说明的分区会让用例变红）。
const struct {
    QString title;
    QString text;
} kGuide[] = {
    {QStringLiteral("已安装的角色包"), QStringLiteral("当前已经装好的角色素材，以及它们占用的空间。")},
    {QStringLiteral("可下载"), QStringLiteral("可以下载到本机的动画分件；装好后对应的动画就能播放。")},
    {QStringLiteral("作者账号"), QStringLiteral("机主的 BiliBili、抖音与 GitHub 账号。")},
    // 常规
    {QStringLiteral("应用启动"), QStringLiteral("开机后要不要自动把桌宠叫起来。")},
    {QStringLiteral("窗口与系统"),
     QStringLiteral("它压在别的窗口上面还是能被盖住，全屏玩游戏时是藏起来还是让鼠标穿透过去（同时收起提醒），以及桌宠会不会出现在截屏录屏里、能不能被拖到别的显示器上。")},
    {QStringLiteral("直播捕获（高级）"), QStringLiteral("让直播工具能枚举并捕获桌宠窗口。")},
    // 桌宠
    {QStringLiteral("显示"), QStringLiteral("桌宠和它的气泡显示多大、多透明。")},
    {QStringLiteral("动画与移动"), QStringLiteral("动作播放多快、待机时自己走动还是原地待着。")},
    {QStringLiteral("拖拽与弹射"), QStringLiteral("拖它、甩它、把它弹出去时的手感。")},
    {QStringLiteral("边缘探头"), QStringLiteral("拖到屏幕边上，它会探出身子看一眼再缩回去。")},
    {QStringLiteral("多开碰撞"), QStringLiteral("多只桌宠之间撞来撞去，撞出声音。")},
    {QStringLiteral("碰撞参数（高级）"), QStringLiteral("调撞击的弹跳、摩擦和力度；数值越小越文静。")},
    // 互动
    {QStringLiteral("点击反馈"), QStringLiteral("点它一下会发生什么：音效、说句话。")},
    {QStringLiteral("位置"), QStringLiteral("锁住之后它就不再被拖动，点它互动照常。")},
    {QStringLiteral("自言自语"), QStringLiteral("没人理它的时候，它多久冒一句话、说什么。")},
    {QStringLiteral("天气"), QStringLiteral("在气泡里带上你所在城市的天气。")},
    // 菜单
    {QStringLiteral("内容与布局"), QStringLiteral("右键菜单长什么样：有哪些项、按什么顺序排。")},
    {QStringLiteral("菜单外观"), QStringLiteral("菜单的配色、圆角、字体和透明度。")},
    {QStringLiteral("高级配色"), QStringLiteral("逐项指定浅色、深色菜单的底色与文字色。")},
    {QStringLiteral("彩蛋入口"), QStringLiteral("菜单里那个小彩蛋，以及它弹出来的图和话。")},
    // DSH 连接
    {QStringLiteral("DSH 连接"),
     QStringLiteral("把对话改由外部服务统一接管（会话、人格、记忆、模型都在那边，桌宠只管显示）；服务未连接会明确提示。识图用的视觉模型也在那边的设置里单独配。")},
    {QStringLiteral("系统通知"),
     QStringLiteral("你没在看聊天窗时（切去干别的），回复和失败会弹到桌面右下角；点一下跳回聊天窗。")},
    {QStringLiteral("助手回复朗读"),
     QStringLiteral("所有回复（对话、文件解读、截图提问、看看屏幕）要不要念出来；音色、语速跟语音报时用同一套。")},
    {QStringLiteral("对话窗口"), QStringLiteral("聊天窗的配色、背景图和透明度。")},
    // 主动识屏
    {QStringLiteral("主动识屏 · 节奏"),
     QStringLiteral("它偶尔看看你正在用的软件，说句话。截图不保存；总开关在「看看屏幕」页签的「主动识屏」卡上。")},
    {QStringLiteral("主动识屏 · 什么时候看"),
     QStringLiteral("什么时候才看：要不要先闲置才看，以及桌宠处于鼠标穿透状态时算不算数。")},
    {QStringLiteral("主动识屏 · 看哪些软件"),
     QStringLiteral("只看你点名的软件；看过留下的痕迹随时能清掉。")},
    {QStringLiteral("主动识屏 · 细调（高级）"),
     QStringLiteral("看得多勤、多久搭一次话、一天最多看几次，以及不花钱的试运行。预设选「自定义参数」时这些参数才生效；手动改参数保存后会自动落成自定义预设。")},
    // Agent 联动
    {QStringLiteral("文案风格与模板"), QStringLiteral("它说话是什么风格，以及一份可以整体替换的文案模板。")},
    {QStringLiteral("自定义台词（逐事件文案）"), QStringLiteral("每个事件各说什么，逐条改；不改也能正常用。")},
    {QStringLiteral("事件气泡文案"), QStringLiteral("按事件分组的气泡台词，一行一条。")},
    // 互动 · 趣味
    {QStringLiteral("抽签"), QStringLiteral("右键「抽支签」出当天的签，一天一支；这里管开关、要不要念、要不要每天提醒。")},
    {QStringLiteral("快捷键"),
     QStringLiteral("给「对话 / 看看屏幕 / 截图提问」各录一个全局组合键；空着就是不绑，右键菜单照常能用。")},
    // 功能
    {QStringLiteral("语音报时"),
     QStringLiteral("几点报时、多久报一次；报的时候出不出声、冒不冒气泡、念不念台词。")},
    {QStringLiteral("本地语音引擎"),
     QStringLiteral("插件合成连不上时用 edge 兜底：本机只剩这一个本地引擎，配置音色、语速与音调。")},
    {QStringLiteral("何时提醒"), QStringLiteral("一天提醒几次，或者自己排几个时间点。")},
    {QStringLiteral("提醒哪些日子"), QStringLiteral("开不开节日提醒、提醒哪些节日。")},
    {QStringLiteral("怎么提醒"), QStringLiteral("出声念、播动画、附一句诗词，各自开不开。")},
    {QStringLiteral("你的生日"), QStringLiteral("填了就在当天有专属祝福。")},
    {QStringLiteral("少用项"), QStringLiteral("自定义节日文案与预览这类偶尔才用的项。")},
    {QStringLiteral("待办提醒"), QStringLiteral("到点了提醒你该做什么；待办条目在右键菜单「待办提醒」面板里增删改。")},
    {QStringLiteral("拖文件解读"), QStringLiteral("把文件拖到桌宠身上，它会读一遍并说点什么。")},
    {QStringLiteral("翻译服务"),
     QStringLiteral("截图动作条上那个「翻译」按钮按列表顺序依次尝试；只把识别出的文字发出去，截图原图不出本机。")},
    // 更新页（C++ 保留的两个分区）
    {QStringLiteral("在线更新"),
     QStringLiteral("看看有没有新版本；有就能直接下载安装，或者去下载页。")},
    {QStringLiteral("关于桌宠"),
     QStringLiteral("现在装的是哪个版本，以及项目主页。")},
};

// 标题带位置编号的分区（截图翻译的供应商卡是「供应商 1 · 百度通用文本翻译」这类动态
// 标题）：静态表按标题逐字对不上，用前缀兜一句通用的。前缀命中即用，不要求逐条登记
// ——否则加一张卡就漏一条描述（旧版 SECTION_PREFIX_GUIDE 同义）。
const struct {
    QString prefix;
    QString text;
} kPrefixGuide[] = {
    {QStringLiteral("供应商 "),
     QStringLiteral("这一家的编号与密钥；位置就是优先级，排在前面的先尝试，失败才换下一家。")},
};

}  // namespace

QString description(const QString &sectionTitle) {
    if (sectionTitle.isEmpty())
        return QString();
    for (const auto &entry : kGuide) {
        if (entry.title == sectionTitle)
            return entry.text;
    }
    for (const auto &entry : kPrefixGuide) {
        if (sectionTitle.startsWith(entry.prefix))
            return entry.text;
    }
    return QString();
}

QLabel *makeDescriptionLabel(const QString &sectionTitle, QWidget *parent) {
    const QString text = description(sectionTitle);
    if (text.isEmpty())
        return nullptr;
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("sectionDescription"));
    label->setWordWrap(true);
    return label;
}

}  // namespace pet::settingsguide
