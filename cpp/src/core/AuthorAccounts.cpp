#include "core/AuthorAccounts.h"

namespace pet::authors {

QList<Account> accounts() {
    // 4.4.228：界面只展示机主三行；原作署名保留在 NOTICE / THIRD_PARTY_NOTICES，不再提供原作者账号链接。
    // 第二个 BiliBili 按机主口径留空——不占一行。抖音按机主要求不做链接。
    return {
        {QStringLiteral("BiliBili"), QStringLiteral("@367752855"),
         QUrl(QStringLiteral("https://space.bilibili.com/367752855")), QString()},
        {QStringLiteral("抖音"), QStringLiteral("@64694387318"), QUrl(), QString()},
        {QStringLiteral("GitHub"), QStringLiteral("@PangBai-x"),
         QUrl(QStringLiteral("https://github.com/PangBai-x")), QString()},
    };
}

QString platformLabel(const Account &account) {
    return account.note.isEmpty() ? account.platform
                                  : QStringLiteral("%1（%2）").arg(account.platform, account.note);
}

}  // namespace pet::authors
