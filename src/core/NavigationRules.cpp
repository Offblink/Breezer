#include "core/NavigationRules.h"

#include <QHostAddress>
#include <QSet>
#include <QUrl>

namespace tb {

bool isHandledScheme(const QString &scheme)
{
    static const QSet<QString> handled = {
        QStringLiteral("http"),        QStringLiteral("https"),      QStringLiteral("file"),
        QStringLiteral("breezer"), QStringLiteral("tenderbrowser"), QStringLiteral("about"),
        QStringLiteral("data"),
        QStringLiteral("blob"),        QStringLiteral("chrome"),     QStringLiteral("devtools"),
        QStringLiteral("edge"),        QStringLiteral("view-source"), QStringLiteral("javascript"),
        QStringLiteral("chrome-untrusted"), QStringLiteral("isolated-app"),
    };
    return handled.contains(scheme.toLower());
}

bool isExternalScheme(const QString &scheme)
{
    const QString s = scheme.toLower();
    return !s.isEmpty() && !isHandledScheme(s);
}

bool shouldShowErrorPage(int webErrorStatus)
{
    // OPERATION_CANCELED (14) covers user stop, download navigation, external
    // protocol cancellation and window.open interception.
    return webErrorStatus != 14;
}

bool isAbortLikeWebError(int webErrorStatus)
{
    return webErrorStatus == 0 || webErrorStatus == 9;
}

ErrorInfo errorInfoForStatus(int status)
{
    ErrorInfo info;
    switch (status) {
    case 1:
    case 2:
    case 3:
    case 4:
    case 5:
        info.title = QStringLiteral("证书无效");
        info.detail = QStringLiteral("该网站的证书有问题，为保护你的安全已阻止访问。");
        break;
    case 6:
        info.title = QStringLiteral("服务器无法连接");
        info.detail = QStringLiteral("无法连接到该网站所在的服务器，请稍后重试。");
        break;
    case 7:
        info.title = QStringLiteral("连接超时");
        info.detail = QStringLiteral("服务器响应时间过长，请检查网络后重试。");
        break;
    case 8:
        info.title = QStringLiteral("服务器响应无效");
        info.detail = QStringLiteral("服务器返回了无法识别的响应。");
        break;
    case 9:
        info.title = QStringLiteral("连接被中断");
        info.detail = QStringLiteral("与服务器的连接被中断，或代理服务器不可用。");
        info.proxyHint = true;
        break;
    case 10:
        info.title = QStringLiteral("连接被重置");
        info.detail = QStringLiteral("服务器重置了连接，请稍后重试。");
        break;
    case 11:
        info.title = QStringLiteral("未连接到网络");
        info.detail = QStringLiteral("请检查网络连接或代理设置。");
        info.proxyHint = true;
        break;
    case 12:
        info.title = QStringLiteral("无法连接");
        info.detail = QStringLiteral("无法建立网络连接，请检查网络或代理设置。");
        info.proxyHint = true;
        break;
    case 13:
        info.title = QStringLiteral("找不到服务器");
        info.detail = QStringLiteral("请检查网址是否正确，或确认网络与代理解析是否正常。");
        info.proxyHint = true;
        break;
    case 15:
        info.title = QStringLiteral("重定向失败");
        info.detail = QStringLiteral("该网站的重定向出现了问题。");
        break;
    case 17:
        info.title = QStringLiteral("需要登录凭据");
        info.detail = QStringLiteral("该网站要求提供有效的身份凭据。");
        break;
    case 18:
        info.title = QStringLiteral("代理需要身份验证");
        info.detail = QStringLiteral("当前代理要求用户名和密码，请在代理设置中检查。");
        info.proxyHint = true;
        break;
    default:
        info.title = QStringLiteral("无法访问此网站");
        info.detail = QStringLiteral("页面加载失败，请重试，或检查网络连接与代理设置。");
        info.proxyHint = true;
        break;
    }
    return info;
}

bool shouldPromptPermission(int kind)
{
    switch (kind) {
    case 1: // microphone
    case 2: // camera
    case 3: // geolocation
    case 4: // notifications
    case 5: // other sensors
    case 6: // clipboard read
    case 8: // file read/write
    case 11: // MIDI system exclusive messages
    case 12: // window management
        return true;
    default:
        return false;
    }
}

QString permissionKindName(int kind)
{
    switch (kind) {
    case 1: return QStringLiteral("麦克风");
    case 2: return QStringLiteral("摄像头");
    case 3: return QStringLiteral("位置");
    case 4: return QStringLiteral("通知");
    case 5: return QStringLiteral("传感器");
    case 6: return QStringLiteral("剪贴板");
    case 7: return QStringLiteral("多个自动下载");
    case 8: return QStringLiteral("文件读写");
    case 9: return QStringLiteral("自动播放");
    case 10: return QStringLiteral("本地字体");
    case 11: return QStringLiteral("MIDI 设备");
    case 12: return QStringLiteral("窗口管理");
    default: return QStringLiteral("未知权限");
    }
}

QString permissionDescription(int kind)
{
    switch (kind) {
    case 1: return QStringLiteral("该站点将可以访问你的麦克风。");
    case 2: return QStringLiteral("该站点将可以访问你的摄像头画面。");
    case 3: return QStringLiteral("该站点将可以获取你的地理位置。");
    case 4: return QStringLiteral("该站点将可以向系统发送通知。");
    case 5: return QStringLiteral("该站点将可以访问本机传感器。");
    case 6: return QStringLiteral("该站点将可以读取你的剪贴板内容。");
    case 8: return QStringLiteral("该站点将可以读取或保存你选择的文件。");
    case 11: return QStringLiteral("该站点将可以控制 MIDI 设备。");
    case 12: return QStringLiteral("该站点将可以管理窗口布局。");
    default: return QStringLiteral("该站点请求一项敏感权限。");
    }
}

QString permissionOrigin(const QString &uri)
{
    const QUrl u(uri);
    if (!u.host().isEmpty()) {
        const QString port = u.port() > 0 ? QStringLiteral(":%1").arg(u.port()) : QString();
        return u.scheme().toLower() + QStringLiteral("://") + u.host().toLower() + port;
    }
    if (!u.scheme().isEmpty())
        return u.scheme().toLower() + QStringLiteral("://");
    return uri;
}

QString externalSchemeName(const QString &scheme)
{
    const QString s = scheme.toLower();
    if (s == QLatin1String("mailto")) return QStringLiteral("邮件");
    if (s == QLatin1String("tel")) return QStringLiteral("电话");
    if (s == QLatin1String("magnet")) return QStringLiteral("磁力链接");
    if (s == QLatin1String("weixin")) return QStringLiteral("微信");
    if (s == QLatin1String("ms-settings")) return QStringLiteral("Windows 设置");
    if (s == QLatin1String("ftp")) return QStringLiteral("FTP");
    if (s == QLatin1String("thunder")) return QStringLiteral("迅雷");
    if (s == QLatin1String("ed2k")) return QStringLiteral("电驴");
    if (s == QLatin1String("zoommtg")) return QStringLiteral("Zoom");
    return QStringLiteral("外部应用");
}

bool isSafeExternalUrl(const QString &url)
{
    const QUrl u(url);
    if (!u.isValid())
        return false;
    const QString s = u.scheme().toLower();
    if (!isExternalScheme(s))
        return false;
    // Never hand file/executable-ish or script schemes to ShellExecute from a
    // page-triggered dialog.
    static const QSet<QString> blocked = {
        QStringLiteral("file"), QStringLiteral("javascript"), QStringLiteral("vbscript"),
        QStringLiteral("data"), QStringLiteral("ms-msdt"), QStringLiteral("search-ms"),
    };
    return !blocked.contains(s);
}

bool isIgnorablePopupUrl(const QString &url)
{
    const QString s = url.trimmed().toLower();
    if (s.isEmpty() || s == QLatin1String("about:blank"))
        return true;
    return s.startsWith(QLatin1String("javascript:"));
}

} // namespace tb
