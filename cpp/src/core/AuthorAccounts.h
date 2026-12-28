#pragma once

#include <QList>
#include <QString>
#include <QUrl>

namespace pet::authors {

/// 「更新与关于」页底部的作者账号（M4-T83，旧版 `pet/settings_about.py` 的
/// `AUTHOR_ACCOUNTS`）。只读：不写配置、不参与重置写回。
struct Account {
    QString platform;  ///< 平台名（BiliBili / 抖音 / GitHub）
    QString handle;    ///< 显示的账号（@…）
    QUrl url;          ///< 主页链接；空 = 这一行不做链接（抖音：纯文本 + 复制）
    QString note;      ///< 平台名后的标注，可空
};

/// 机主三行，顺序即展示顺序。
QList<Account> accounts();

/// 平台名（带标注，若 note 非空）。
QString platformLabel(const Account &account);

}  // namespace pet::authors
