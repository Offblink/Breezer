#include "shell/ShellController.h"

#include "core/BrowserStore.h"
#include "core/CompatProbe.h"
#include "core/Crypto.h"
#include "core/DefaultBrowser.h"
#include "core/EdgeImport.h"
#include "core/FaviconFetcher.h"
#include "core/FileAccept.h"
#include "core/NavigationRules.h"
#include "core/download/DownloadManager.h"
#include "core/Omnibox.h"
#include "core/ProbeParse.h"
#include "core/route/LocalStaticServer.h"
#include "core/route/RouteRules.h"
#include "core/SuggestProvider.h"
#include "core/TenderPickerClient.h"
#include "engine/WebView2Engine.h"
#include "shell/FileDragSource.h"

#include <QAbstractNativeEventFilter>
#include <QClipboard>
#include <QColor>
#include <QCoreApplication>
#include <QIcon>
#include <QDateTime>
#include <QDebug>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QGuiApplication>
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QScreen>
#include <QSet>
#include <QSettings>
#include <QSharedPointer>
#include <QStandardPaths>
#include <QStyleHints>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QWindow>

#include <algorithm>

#include <windows.h>
#include <dwmapi.h>
#include <ole2.h>
#include <shellapi.h>
#include <shobjidl.h>

namespace {

const int kZoomSteps[] = {25, 33, 50, 67, 75, 80, 90, 100, 110, 125, 150, 175, 200, 250, 300, 400, 500};

QJsonArray rectArray(const QRect &r)
{
    return QJsonArray{r.x(), r.y(), r.width(), r.height()};
}

QJsonArray rectFArray(const QRectF &r)
{
    return QJsonArray{r.x(), r.y(), r.width(), r.height()};
}

bool imageLooksBlank(const QImage &img)
{
    if (img.isNull())
        return true;
    int lit = 0;
    int samples = 0;
    const int stepX = qMax(1, img.width() / 64);
    const int stepY = qMax(1, img.height() / 64);
    for (int y = 0; y < img.height(); y += stepY) {
        const QRgb *row = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); x += stepX) {
            ++samples;
            const QRgb c = row[x];
            if (qRed(c) > 4 || qGreen(c) > 4 || qBlue(c) > 4)
                ++lit;
        }
    }
    return samples == 0 || lit * 100 < samples;
}

QImage copyDib(const void *bits, int w, int h)
{
    QImage img(w, h, QImage::Format_RGB32);
    const auto *src = static_cast<const uchar *>(bits);
    for (int row = 0; row < h; ++row) {
        memcpy(img.scanLine(row), src + static_cast<size_t>(row) * w * 4,
               static_cast<size_t>(w) * 4);
        QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(row));
        for (int x = 0; x < w; ++x)
            line[x] |= 0xFF000000u;
    }
    return img;
}

QRect extendedFrame(HWND hwnd)
{
    RECT r{};
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r)))) {
        if (r.right > r.left && r.bottom > r.top)
            return QRect(r.left, r.top, r.right - r.left, r.bottom - r.top);
    }
    RECT wr{};
    GetWindowRect(hwnd, &wr);
    return QRect(wr.left, wr.top, wr.right - wr.left, wr.bottom - wr.top);
}

QImage captureScreenRect(const QRect &r)
{
    if (r.width() <= 0 || r.height() <= 0)
        return QImage();
    HDC screen = GetDC(nullptr);
    if (!screen)
        return QImage();
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = r.width();
    bmi.bmiHeader.biHeight = -r.height();
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HBITMAP bmp = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    QImage result;
    if (mem && bmp && bits) {
        HGDIOBJ old = SelectObject(mem, bmp);
        BitBlt(mem, 0, 0, r.width(), r.height(), screen, r.x(), r.y(), SRCCOPY);
        GdiFlush();
        result = copyDib(bits, r.width(), r.height());
        SelectObject(mem, old);
    }
    if (bmp)
        DeleteObject(bmp);
    if (mem)
        DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return result;
}

QImage capturePrintWindow(HWND hwnd, const QRect &frame)
{
    RECT wr{};
    if (!GetWindowRect(hwnd, &wr))
        return QImage();
    const int w = wr.right - wr.left;
    const int h = wr.bottom - wr.top;
    if (w <= 0 || h <= 0)
        return QImage();
    HDC screen = GetDC(nullptr);
    if (!screen)
        return QImage();
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HBITMAP bmp = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    QImage result;
    if (mem && bmp && bits) {
        HGDIOBJ old = SelectObject(mem, bmp);
        const BOOL ok = PrintWindow(hwnd, mem, PW_RENDERFULLCONTENT);
        GdiFlush();
        if (ok) {
            QImage shot = copyDib(bits, w, h);
            if (!imageLooksBlank(shot)) {
                const QPoint offset = frame.topLeft() - QPoint(wr.left, wr.top);
                result = shot.copy(QRect(offset, frame.size()).intersected(shot.rect()));
            }
        }
        SelectObject(mem, old);
    }
    if (bmp)
        DeleteObject(bmp);
    if (mem)
        DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return result;
}

QString pageTitle(const QString &page)
{
    if (page == QLatin1String("newtab"))
        return QStringLiteral("新标签页");
    if (page == QLatin1String("settings"))
        return QStringLiteral("设置");
    if (page == QLatin1String("downloads"))
        return QStringLiteral("下载");
    if (page == QLatin1String("routing"))
        return QStringLiteral("路由与代理");
    if (page == QLatin1String("history"))
        return QStringLiteral("历史");
    if (page == QLatin1String("bookmarks"))
        return QStringLiteral("书签");
    if (page == QLatin1String("diagnostics"))
        return QStringLiteral("诊断");
    if (page == QLatin1String("error"))
        return QStringLiteral("无法访问此网站");
    if (page == QLatin1String("view-source"))
        return QStringLiteral("网页源代码");
    return page;
}

bool isOpenableInternalPage(const QString &page)
{
    const QString p = page.toLower();
    return p == QLatin1String("newtab") || p == QLatin1String("settings")
        || p == QLatin1String("downloads") || p == QLatin1String("routing")
        || p == QLatin1String("history") || p == QLatin1String("bookmarks")
        || p == QLatin1String("diagnostics");
}

QString tabLetter(const QString &title, const QString &url, const QString &internal)
{
    if (internal == QLatin1String("newtab"))
        return QStringLiteral("T");
    if (internal == QLatin1String("settings"))
        return QStringLiteral("设");
    if (internal == QLatin1String("downloads"))
        return QStringLiteral("下");
    if (internal == QLatin1String("routing"))
        return QStringLiteral("路");
    if (internal == QLatin1String("history"))
        return QStringLiteral("历");
    if (internal == QLatin1String("bookmarks"))
        return QStringLiteral("书");
    if (internal == QLatin1String("diagnostics"))
        return QStringLiteral("诊");
    QString host = QUrl(url).host();
    if (host.startsWith(QLatin1String("www.")))
        host = host.mid(4);
    if (!host.isEmpty())
        return host.left(1).toUpper();
    const QString t = title.trimmed();
    return t.isEmpty() ? QStringLiteral("·") : t.left(1).toUpper();
}

// M5 accent palette (same 20 names/colors as Tender's Metro tokens).
struct AccentToken {
    const char *name;
    const char *color;
    const char *onColor;
};

const QVector<AccentToken> &accentTokens()
{
    static const QVector<AccentToken> list = {
        {"amber", "#FFB900", "#000000"},
        {"brown", "#825A2C", "#FFFFFF"},
        {"cobalt", "#0050EF", "#FFFFFF"},
        {"crimson", "#A20025", "#FFFFFF"},
        {"cyan", "#1BA1E2", "#000000"},
        {"emerald", "#008A00", "#FFFFFF"},
        {"green", "#60A917", "#FFFFFF"},
        {"indigo", "#6A00FF", "#FFFFFF"},
        {"lime", "#A4C400", "#000000"},
        {"magenta", "#D80073", "#FFFFFF"},
        {"mauve", "#76608A", "#FFFFFF"},
        {"olive", "#6D8764", "#FFFFFF"},
        {"orange", "#FA6800", "#FFFFFF"},
        {"pink", "#F472D0", "#FFFFFF"},
        {"purple", "#7A3B7E", "#FFFFFF"},
        {"red", "#E51400", "#FFFFFF"},
        {"sienna", "#A0522D", "#FFFFFF"},
        {"steel", "#647687", "#FFFFFF"},
        {"teal", "#00ABA9", "#000000"},
        {"violet", "#AA00FF", "#FFFFFF"},
    };
    return list;
}

bool isValidAccent(const QString &name)
{
    for (const AccentToken &a : accentTokens()) {
        if (name == QLatin1String(a.name))
            return true;
    }
    return false;
}

bool isValidSearchEngine(const QString &engine)
{
    return engine == QLatin1String("bing") || engine == QLatin1String("baidu")
        || engine == QLatin1String("google") || engine == QLatin1String("duckduckgo");
}

QString titleForUrl(const QString &url)
{
    const QUrl u(url);
    if (!u.host().isEmpty())
        return u.host();
    if (u.scheme() == QLatin1String("file"))
        return QFileInfo(u.toLocalFile()).fileName().isEmpty() ? QStringLiteral("本地文件")
                                                               : QFileInfo(u.toLocalFile()).fileName();
    return url;
}

QString defaultDownloadDir()
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (dir.isEmpty())
        dir = QDir(QDir::homePath()).filePath(QStringLiteral("Downloads"));
    return QDir::cleanPath(dir);
}

bool hasCliProxyArgs(const QStringList &args)
{
    for (const QString &arg : args) {
        if (arg.startsWith(QLatin1String("--proxy-server="))
            || arg == QLatin1String("--no-proxy-server"))
            return true;
    }
    return false;
}

QString jsStringLiteral(const QString &text)
{
    const QByteArray arr = QJsonDocument(QJsonArray{text}).toJson(QJsonDocument::Compact);
    return QString::fromUtf8(arr.mid(1, arr.size() - 2));
}

// Auto-fill the first login form on the page with saved credentials. Only
// fills empty fields and dispatches input/change so reactive sites notice.
QString passwordFillScript(const QString &user, const QString &pass)
{
    static const char *kTemplate = R"JS((function(){
  var pw = document.querySelector('input[type="password"]');
  if (!pw || pw.value) return 'skip';
  var scope = pw.form || document;
  var inputs = scope.querySelectorAll('input');
  var userInput = null, i;
  for (i = 0; i < inputs.length; ++i) {
    var el = inputs[i];
    if (el === pw) continue;
    var t = (el.type || 'text').toLowerCase();
    if (t === 'email' || (el.autocomplete || '').toLowerCase() === 'username') { userInput = el; break; }
  }
  if (!userInput) {
    for (i = 0; i < inputs.length; ++i) {
      var e2 = inputs[i], t2 = (e2.type || 'text').toLowerCase();
      if (t2 !== 'text' && t2 !== 'email' && t2 !== 'tel') continue;
      var n = ((e2.name || '') + ' ' + (e2.id || '') + ' ' + (e2.placeholder || '')).toLowerCase();
      if (n.indexOf('user') >= 0 || n.indexOf('login') >= 0 || n.indexOf('email') >= 0
          || n.indexOf('account') >= 0 || n.indexOf('账号') >= 0 || n.indexOf('用户名') >= 0) { userInput = e2; break; }
    }
  }
  if (!userInput) {
    for (i = 0; i < inputs.length; ++i) {
      var e3 = inputs[i], t3 = (e3.type || 'text').toLowerCase();
      if (t3 === 'text' || t3 === 'email') { userInput = e3; break; }
    }
  }
  function setVal(el, v) {
    if (!el) return;
    try {
      var d = Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value');
      if (d && d.set) d.set.call(el, v); else el.value = v;
    } catch (e) { el.value = v; }
    el.dispatchEvent(new Event('input', {bubbles: true}));
    el.dispatchEvent(new Event('change', {bubbles: true}));
  }
  if (userInput) setVal(userInput, __USER__);
  setVal(pw, __PASS__);
  return 'filled';
})())JS";
    QString script = QString::fromUtf8(kTemplate);
    script.replace(QStringLiteral("__USER__"), jsStringLiteral(user));
    script.replace(QStringLiteral("__PASS__"), jsStringLiteral(pass));
    return script;
}

QString edgeUserDataDir()
{
    const QString local = qEnvironmentVariable("LOCALAPPDATA");
    if (local.isEmpty())
        return QString();
    return QDir(local).filePath(QStringLiteral("Microsoft/Edge/User Data"));
}

QString normalizeCredentialHost(const QString &input)
{
    QString s = input.trimmed().toLower();
    if (s.isEmpty())
        return QString();
    if (s.contains(QStringLiteral("://"))) {
        s = QUrl(s).host();
    } else if (s.contains(QLatin1Char('/'))) {
        s = s.left(s.indexOf(QLatin1Char('/')));
    }
    if (s.contains(QLatin1Char(':')))
        s = s.left(s.indexOf(QLatin1Char(':')));
    if (s.startsWith(QLatin1String("www.")))
        s = s.mid(4);
    return s;
}

// Make a frameless top-level window a first-class "snappable" window for
// Windows 11 (native Win+Arrow, Snap Assist candidate list). WM_NCCALCSIZE is
// swallowed in the native event filter so no native frame/caption appears.
void enableNativeSnapStyles(HWND hwnd)
{
    if (!hwnd)
        return;
    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    style |= WS_THICKFRAME | WS_MAXIMIZEBOX | WS_MINIMIZEBOX | WS_SYSMENU;
    if (style == GetWindowLongPtrW(hwnd, GWL_STYLE))
        return;
    SetWindowLongPtrW(hwnd, GWL_STYLE, style);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

QString hwndToString(HWND hwnd)
{
    return QStringLiteral("0x%1").arg(reinterpret_cast<quintptr>(hwnd), 0, 16);
}

HWND stringToHwnd(const QString &value)
{
    QString v = value.trimmed();
    if (v.startsWith(QStringLiteral("0x")) || v.startsWith(QStringLiteral("0X")))
        v = v.mid(2);
    bool ok = false;
    const qulonglong id = v.toULongLong(&ok, 16);
    return ok ? reinterpret_cast<HWND>(static_cast<quintptr>(id)) : nullptr;
}

QString windowTitleFor(HWND hwnd)
{
    wchar_t buf[512]{};
    const int n = GetWindowTextW(hwnd, buf, 511);
    return QString::fromWCharArray(buf, n).trimmed();
}

void raiseWindowEx(HWND hwnd)
{
    if (!hwnd || !IsWindow(hwnd))
        return;
    if (IsIconic(hwnd))
        ShowWindow(hwnd, SW_RESTORE);
    if (!IsWindowVisible(hwnd))
        ShowWindow(hwnd, SW_SHOW);
    AllowSetForegroundWindow(ASFW_ANY);

    const HWND fg = GetForegroundWindow();
    if (fg == hwnd) {
        BringWindowToTop(hwnd);
        return;
    }
    const DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    const DWORD targetThread = GetWindowThreadProcessId(hwnd, nullptr);
    const DWORD curThread = GetCurrentThreadId();
    const bool attachFg = fgThread && fgThread != curThread
        && AttachThreadInput(curThread, fgThread, TRUE);
    const bool attachTarget = targetThread && targetThread != curThread
        && targetThread != fgThread && AttachThreadInput(curThread, targetThread, TRUE);

    if (IsIconic(hwnd))
        ShowWindow(hwnd, SW_RESTORE);
    SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    SetActiveWindow(hwnd);
    if (GetForegroundWindow() != hwnd) {
        // Topmost round-trip is the reliable fallback when the foreground lock
        // denies SetForegroundWindow even with thread input attached.
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetForegroundWindow(hwnd);
    }
    if (GetForegroundWindow() != hwnd)
        SwitchToThisWindow(hwnd, TRUE);

    if (attachTarget)
        AttachThreadInput(curThread, targetThread, FALSE);
    if (attachFg)
        AttachThreadInput(curThread, fgThread, FALSE);
}

void forceForegroundQWindow(QWindow *window)
{
    if (!window)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd)
        return;
    if (IsIconic(hwnd))
        ShowWindow(hwnd, SW_RESTORE);
    else
        ShowWindow(hwnd, SW_SHOW);
    const HWND fg = GetForegroundWindow();
    const DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    const DWORD curThread = GetCurrentThreadId();
    const bool attached = fgThread && fgThread != curThread
        && AttachThreadInput(curThread, fgThread, TRUE);
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    if (GetForegroundWindow() != hwnd)
        SwitchToThisWindow(hwnd, TRUE);
    if (attached)
        AttachThreadInput(curThread, fgThread, FALSE);
    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (!(exStyle & WS_EX_TOPMOST)) {
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        SetForegroundWindow(hwnd);
    }
    window->requestActivate();
}

bool sendTaggedKey(int vk, bool down)
{
    UINT mapped = MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC_EX);
    const bool extended = ((mapped & 0xFF00) == 0xE000);
    WORD scan = static_cast<WORD>(mapped & 0xFF);
    if (scan == 0)
        scan = static_cast<WORD>(MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC));
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = 0;
    input.ki.wScan = scan;
    DWORD flags = KEYEVENTF_SCANCODE;
    if (extended)
        flags |= KEYEVENTF_EXTENDEDKEY;
    if (!down)
        flags |= KEYEVENTF_KEYUP;
    input.ki.dwFlags = flags;
    input.ki.dwExtraInfo = static_cast<ULONG_PTR>(0x42524545); // "BREE"
    return SendInput(1, &input, sizeof(input)) == 1;
}

bool synthesizeWinArrow(bool right)
{
    const int arrow = right ? VK_RIGHT : VK_LEFT;
    const bool winDown = sendTaggedKey(VK_LWIN, true);
    const bool arrowDown = sendTaggedKey(arrow, true);
    const bool arrowUp = sendTaggedKey(arrow, false);
    const bool winUp = sendTaggedKey(VK_LWIN, false);
    return winDown && arrowDown && arrowUp && winUp;
}

bool foregroundIsWindow(HWND target)
{
    const HWND fg = GetForegroundWindow();
    return fg && (fg == target || GetAncestor(fg, GA_ROOT) == target);
}

bool isSnapAssistCandidate(HWND hwnd)
{
    if (!hwnd || !IsWindow(hwnd) || !IsWindowVisible(hwnd))
        return false;
    if (GetAncestor(hwnd, GA_ROOT) != hwnd)
        return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == GetCurrentProcessId())
        return false;
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)))
        && cloaked)
        return false;
    const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    const bool tool = (ex & WS_EX_TOOLWINDOW) != 0;
    const bool app = (ex & WS_EX_APPWINDOW) != 0;
    if (tool && !app)
        return false;
    if ((ex & WS_EX_NOACTIVATE) != 0)
        return false;
    if (GetWindow(hwnd, GW_OWNER) && !app)
        return false;
    wchar_t clsBuf[128]{};
    const int clsLen = GetClassNameW(hwnd, clsBuf, 127);
    const QString cls = QString::fromWCharArray(clsBuf, clsLen);
    static const QStringList kShellClasses = {
        QStringLiteral("Progman"),
        QStringLiteral("WorkerW"),
        QStringLiteral("Shell_TrayWnd"),
        QStringLiteral("Shell_SecondaryTrayWnd"),
        QStringLiteral("Windows.UI.Core.CoreWindow"),
        QStringLiteral("TaskListThumbnailWnd"),
        QStringLiteral("ForegroundStaging"),
        QStringLiteral("MultitaskingViewFrame"),
        QStringLiteral("XamlExplorerHostIslandWindow"),
        QStringLiteral("SysShadow"),
        QStringLiteral("IME"),
        QStringLiteral("MSCTFIME UI")
    };
    if (kShellClasses.contains(cls))
        return false;
    if (windowTitleFor(hwnd).isEmpty())
        return false;
    RECT rc{};
    if (!GetWindowRect(hwnd, &rc))
        return false;
    if (rc.right - rc.left < 40 || rc.bottom - rc.top < 40)
        return false;
    return true;
}

bool urlLooksLikeImage(const QString &url)
{
    QString s = url.trimmed().toLower();
    if (s.startsWith(QLatin1String("data:image/")))
        return true;
    if (!s.startsWith(QLatin1String("http://")) && !s.startsWith(QLatin1String("https://"))
        && !s.contains(QLatin1String("://")))
        return false;
    const QString path = QUrl(url).path().toLower();
    for (const char *ext : {"png", "jpg", "jpeg", "gif", "webp", "bmp", "svg", "ico", "avif",
                            "apng", "jfif", "tif", "tiff"}) {
        if (path.endsWith(QStringLiteral(".") + QLatin1String(ext)))
            return true;
    }
    return false;
}

QString sanitizeFilePart(const QString &input, int maxLen = 120)
{
    QString out;
    out.reserve(input.size());
    for (const QChar c : input) {
        if (c.unicode() < 32 || QStringLiteral("<>:\"/\\|?*").contains(c))
            out += QLatin1Char('_');
        else
            out += c;
    }
    out = out.trimmed();
    while (out.endsWith(QLatin1Char('.')) || out.endsWith(QLatin1Char(' ')))
        out.chop(1);
    if (out.size() > maxLen)
        out = out.left(maxLen);
    return out;
}

QString sanitizeExtension(const QString &input)
{
    QString e = input.trimmed().toLower();
    while (e.startsWith(QLatin1Char('.')))
        e = e.mid(1);
    QString out;
    for (const QChar c : e) {
        if (c.isLetterOrNumber() && c.unicode() < 128)
            out += c;
    }
    if (out.size() > 12)
        out = out.left(12);
    return out;
}

void suggestedImageFile(const QString &url, QString *stem, QString *ext)
{
    QString name = QFileInfo(QUrl(url).path()).fileName();
    name = QUrl::fromPercentEncoding(name.toUtf8());
    if (name.isEmpty())
        name = QStringLiteral("image");
    QString e = QFileInfo(name).suffix().toLower();
    QString base = name;
    if (!e.isEmpty() && e.size() <= 12) {
        base = name.left(name.size() - e.size() - 1);
    } else {
        e = QStringLiteral("png");
    }
    base = sanitizeFilePart(base);
    if (base.isEmpty())
        base = QStringLiteral("image");
    if (ext)
        *ext = sanitizeExtension(e);
    if (stem)
        *stem = base;
}

QString dropCandidateFromBytes(const QByteArray &raw, bool utf16)
{
    QString text;
    if (utf16) {
        const int chars = qMin(int(raw.size() / 2), 4096);
        if (chars > 0) {
            QVector<wchar_t> buf(chars);
            memcpy(buf.data(), raw.constData(), size_t(chars) * 2);
            while (!buf.isEmpty() && buf.last() == 0)
                buf.removeLast();
            text = QString::fromWCharArray(buf.constData(), buf.size());
        }
    } else {
        QByteArray trimmed = raw;
        while (!trimmed.isEmpty() && trimmed.endsWith('\0'))
            trimmed.chop(1);
        if (trimmed.size() > 4096)
            trimmed = trimmed.left(4096);
        text = QString::fromUtf8(trimmed);
    }
    const QStringList lines = text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")),
                                         Qt::SkipEmptyParts);
    for (QString line : lines) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        // text/html fallback: pull the href out of an anchor.
        if (line.startsWith(QLatin1String("<")) || line.contains(QLatin1String("href"))) {
            const QRegularExpression hrefRe(
                QStringLiteral("href\\s*=\\s*[\"']([^\"']+)[\"']"),
                QRegularExpression::CaseInsensitiveOption);
            const auto m = hrefRe.match(line);
            if (m.hasMatch()) {
                line = m.captured(1);
                line.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
            } else {
                continue;
            }
        }
        const QUrl u(line);
        if (u.isValid() && (u.scheme() == QLatin1String("http")
                            || u.scheme() == QLatin1String("https")))
            return u.toString();
    }
    return QString();
}

QString dropUrlFromDataObject(IDataObject *data)
{
    if (!data)
        return QString();
    auto readFormat = [data](CLIPFORMAT fmt, QByteArray *out) -> bool {
        if (!fmt)
            return false;
        FORMATETC fe{};
        fe.cfFormat = fmt;
        fe.dwAspect = DVASPECT_CONTENT;
        fe.lindex = -1;
        fe.tymed = TYMED_HGLOBAL;
        STGMEDIUM st{};
        if (FAILED(data->GetData(&fe, &st)))
            return false;
        bool ok = false;
        if (st.tymed == TYMED_HGLOBAL && st.hGlobal) {
            const SIZE_T sz = GlobalSize(st.hGlobal);
            if (const void *p = GlobalLock(st.hGlobal)) {
                const int len = int(qMin<SIZE_T>(sz, 256 * 1024));
                if (len > 0) {
                    *out = QByteArray(static_cast<const char *>(p), len);
                    ok = true;
                }
                GlobalUnlock(st.hGlobal);
            }
        }
        ReleaseStgMedium(&st);
        return ok;
    };
    QByteArray bytes;
    // Chromium link drags usually expose UniformResourceLocatorW first.
    const CLIPFORMAT urlW = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"UniformResourceLocatorW"));
    if (readFormat(urlW, &bytes)) {
        const QString u = dropCandidateFromBytes(bytes, true);
        if (!u.isEmpty())
            return u;
    }
    const CLIPFORMAT urlA = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"UniformResourceLocator"));
    if (readFormat(urlA, &bytes)) {
        const QString u = dropCandidateFromBytes(bytes, false);
        if (!u.isEmpty())
            return u;
    }
    if (readFormat(CF_UNICODETEXT, &bytes)) {
        const QString u = dropCandidateFromBytes(bytes, true);
        if (!u.isEmpty())
            return u;
    }
    const CLIPFORMAT uriList = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"text/uri-list"));
    if (readFormat(uriList, &bytes)) {
        const QString u = dropCandidateFromBytes(bytes, false);
        if (!u.isEmpty())
            return u;
    }
    if (readFormat(CF_TEXT, &bytes)) {
        const QString u = dropCandidateFromBytes(bytes, false);
        if (!u.isEmpty())
            return u;
    }
    const CLIPFORMAT htmlFmt = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"text/html"));
    if (readFormat(htmlFmt, &bytes)) {
        const QString u = dropCandidateFromBytes(bytes, false);
        if (!u.isEmpty())
            return u;
    }
    return QString();
}

// OLE drop target registered on the browser's top-level HWND so dragging a
// link from the page and releasing it over the tab strip opens a new tab.
// (Drops over the WebView2 content area are handled by Chromium itself.)
class LinkDropTarget : public IDropTarget
{
public:
    explicit LinkDropTarget(ShellController *controller)
        : m_controller(controller)
    {
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDropTarget) {
            *ppv = static_cast<IDropTarget *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(++m_ref); }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG r = ULONG(--m_ref);
        if (r == 0)
            delete this;
        return r;
    }

    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject *data, DWORD, POINTL pt, DWORD *effect) override
    {
        releaseData();
        m_data = data;
        if (m_data)
            m_data->AddRef();
        m_url = dropUrlFromDataObject(data);
        updateEffect(pt, effect);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DragOver(DWORD, POINTL pt, DWORD *effect) override
    {
        if (m_url.isEmpty() && m_data)
            m_url = dropUrlFromDataObject(m_data);
        updateEffect(pt, effect);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DragLeave() override
    {
        releaseData();
        if (m_controller)
            m_controller->setLinkDropHover(false);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Drop(IDataObject *data, DWORD, POINTL pt, DWORD *effect) override
    {
        QString url = m_url;
        if (url.isEmpty())
            url = dropUrlFromDataObject(data ? data : m_data);
        releaseData();
        bool accepted = false;
        if (m_controller) {
            m_controller->setLinkDropHover(false);
            accepted = !url.isEmpty() && m_controller->acceptLinkDropAt(pt.x, pt.y);
            if (accepted)
                m_controller->dropLinks(QStringList{url}, pt.x, pt.y);
        }
        if (effect) {
            const DWORD allowed = *effect;
            if (accepted)
                *effect = (allowed & DROPEFFECT_COPY) ? DROPEFFECT_COPY
                         : ((allowed & DROPEFFECT_LINK) ? DROPEFFECT_LINK : DROPEFFECT_COPY);
            else
                *effect = DROPEFFECT_NONE;
        }
        return S_OK;
    }

private:
    void updateEffect(POINTL pt, DWORD *effect)
    {
        const bool ok = !m_url.isEmpty() && m_controller
            && m_controller->acceptLinkDropAt(pt.x, pt.y);
        if (m_controller)
            m_controller->setLinkDropHover(ok);
        if (effect) {
            const DWORD allowed = *effect;
            if (!ok)
                *effect = DROPEFFECT_NONE;
            else if (allowed & DROPEFFECT_COPY)
                *effect = DROPEFFECT_COPY;
            else if (allowed & DROPEFFECT_LINK)
                *effect = DROPEFFECT_LINK;
            else
                *effect = DROPEFFECT_COPY;
        }
    }
    void releaseData()
    {
        if (m_data) {
            m_data->Release();
            m_data = nullptr;
        }
        m_url.clear();
    }

    QPointer<ShellController> m_controller;
    IDataObject *m_data = nullptr;
    QString m_url;
    long m_ref = 1;
};

// Process-wide shared state: one WebView2 environment, one SQLite store,
// multiple browser windows.
QPointer<WebView2Env> g_env;
QPointer<BrowserStore> g_store;
QVector<QPointer<ShellController>> g_windows;
QPointer<ShellController> g_snapAssistHost;
QSharedPointer<tb::RouteRules> g_routeRules;
QVector<QJsonObject> g_routeHits;
QPointer<tb::DownloadManager> g_downloadManager;
QJsonArray g_downloadEvents;

QString sessionFilePath(const QString &configDir)
{
    return QDir(configDir).filePath(QStringLiteral("session.json"));
}

QRect clampGeometryToScreen(const QRect &r)
{
    if (!r.isValid() || r.width() < 200 || r.height() < 200)
        return r;
    QScreen *screen = QGuiApplication::screenAt(r.center());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (!screen)
        return r;
    const QRect avail = screen->availableGeometry();
    int w = qMax(760, qMin(r.width(), avail.width()));
    int h = qMax(480, qMin(r.height(), avail.height()));
    int x = qMin(qMax(r.x(), avail.left()), avail.right() - w + 1);
    int y = qMin(qMax(r.y(), avail.top()), avail.bottom() - h + 1);
    return QRect(x, y, w, h);
}

void openWithEdge(const QString &url)
{
    if (url.isEmpty())
        return;
    const QStringList candidates = {
        QStringLiteral("C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe"),
        QStringLiteral("C:/Program Files/Microsoft/Edge/Application/msedge.exe"),
    };
    for (const QString &exe : candidates) {
        if (QFileInfo::exists(exe)) {
            QProcess::startDetached(exe, QStringList{url});
            return;
        }
    }
    const std::wstring wUrl = url.toStdWString();
    const HINSTANCE h = ShellExecuteW(nullptr, L"open", wUrl.c_str(), nullptr, nullptr,
                                      SW_SHOWNORMAL);
    Q_UNUSED(h);
}

void shellOpenExternal(const QString &url)
{
    const std::wstring wUrl = url.toStdWString();
    ShellExecuteW(nullptr, L"open", wUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

bool isQuickWindowHwnd(HWND hwnd)
{
    if (!hwnd)
        return false;
    const auto windows = QGuiApplication::allWindows();
    for (QWindow *w : windows) {
        if (w && qobject_cast<QQuickWindow *>(w)
            && reinterpret_cast<HWND>(w->winId()) == hwnd)
            return true;
    }
    return false;
}

// Windows 11 paints a 1px square DWM border around top-level windows (even
// frameless Qt.Popup windows), which shows through rounded alpha corners as a
// "transparent square frame". Strip frame styles and disable DWM corners/border
// for every QML window we own, matching the main browser window.
void styleFramelessQuickWindow(HWND hwnd)
{
    if (!hwnd || !isQuickWindowHwnd(hwnd))
        return;
    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    const LONG_PTR cleaned = style & ~(WS_BORDER | WS_DLGFRAME | WS_CAPTION);
    if (cleaned != style) {
        SetWindowLongPtrW(hwnd, GWL_STYLE, cleaned);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    const DWORD cornerPref = 1; // DWMWCP_DONOTROUND
    DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &cornerPref,
                          sizeof(cornerPref));
    const DWORD borderColor = 0xFFFFFFFE; // DWMWA_COLOR_NONE
    DwmSetWindowAttribute(hwnd, 34 /* DWMWA_BORDER_COLOR */, &borderColor, sizeof(borderColor));
}

// Intercepts WM_CLOSE on every browser main window so closing with active
// downloads can ask for confirmation (Qt 6 QQuickWindow::closing cannot cancel
// a close). Non-browser top-level windows (dialogs/popups) pass through.
class CloseEventFilter : public QAbstractNativeEventFilter
{
public:
    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override
    {
        if (eventType != "windows_generic_MSG" && eventType != "windows_dispatcher_MSG")
            return false;
        MSG *msg = static_cast<MSG *>(message);
        if (!msg)
            return false;
        if (msg->message == WM_SHOWWINDOW && msg->wParam) {
            styleFramelessQuickWindow(msg->hwnd);
            return false;
        }
        if (msg->message == WM_NCCALCSIZE && msg->wParam) {
            for (const QPointer<ShellController> &w : g_windows) {
                if (!w || !w->mainWindow())
                    continue;
                if (reinterpret_cast<HWND>(w->mainWindow()->winId()) == msg->hwnd) {
                    if (result)
                        *result = 0; // keep the QML surface edge-to-edge
                    return true;
                }
            }
            return false;
        }
        if (msg->message == WM_SYSCOMMAND
            && (UINT(msg->wParam) & 0xFFF0u) == SC_MINIMIZE) {
            // Route every native minimize entry point (Win+Down, taskbar
            // click, shell verbs) through the QML fade instead of minimizing
            // instantly.
            for (const QPointer<ShellController> &w : g_windows) {
                if (!w || !w->mainWindow())
                    continue;
                if (reinterpret_cast<HWND>(w->mainWindow()->winId()) != msg->hwnd)
                    continue;
                QMetaObject::invokeMethod(w->mainWindow(), "minimizeWindow");
                if (result)
                    *result = 0;
                return true;
            }
            return false;
        }
        if (msg->message != WM_CLOSE)
            return false;
        for (const QPointer<ShellController> &w : g_windows) {
            if (!w || !w->mainWindow())
                continue;
            if (reinterpret_cast<HWND>(w->mainWindow()->winId()) != msg->hwnd)
                continue;
            if (w->closeConfirmed())
                return false; // let the confirmed close through
            QMetaObject::invokeMethod(w.data(), "handleCloseRequested", Qt::QueuedConnection);
            return true;
        }
        return false;
    }
};

CloseEventFilter *g_closeFilter = nullptr;

} // namespace

ShellController::ShellController(const LaunchOptions &options, QObject *parent)
    : QObject(parent)
    , m_options(options)
{
    m_tenderPicker = new TenderPickerClient(this);
    if (!m_options.tenderPickerIpc.trimmed().isEmpty())
        m_tenderPicker->setServerName(m_options.tenderPickerIpc);
    connect(m_tenderPicker, &TenderPickerClient::finished, this,
            &ShellController::onTenderPickerFinished);
}

ShellController::~ShellController()
{
    shutdown();
    delete m_qml;
    m_qml = nullptr;
}

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------

bool ShellController::start()
{
    const bool probeMode = !m_options.compatProbeFile.isEmpty() || !m_options.probeFile.isEmpty()
        || !m_options.tabsProbeFile.isEmpty() || !m_options.evalFile.isEmpty()
        || !m_options.routeProbeFile.isEmpty() || m_options.downloadTest;
    m_probeMode = probeMode;

    // ---- shared store / settings ----
    if (!g_store) {
        g_store = new BrowserStore(qApp);
        QString storeError;
        if (!g_store->open(QDir(m_options.configDir).filePath(QStringLiteral("browser.db")),
                           &storeError))
            qWarning().noquote() << "Breezer: store open failed:" << storeError;
    }
    m_store = g_store;
    m_settings = std::make_unique<QSettings>(
        QDir(m_options.configDir).filePath(QStringLiteral("config.ini")), QSettings::IniFormat);
    loadSettings();
    m_toastTimer = new QTimer(this);
    m_toastTimer->setSingleShot(true);
    connect(m_toastTimer, &QTimer::timeout, this, [this]() { dismissToast(); });
    m_transferHideTimer = new QTimer(this);
    m_transferHideTimer->setSingleShot(true);
    connect(m_transferHideTimer, &QTimer::timeout, this, [this]() {
        bool active = false;
        for (const QVariantMap &m : m_downloads) {
            const QString s = m.value(QStringLiteral("state")).toString();
            if (s == QLatin1String("active") || s == QLatin1String("queued")
                || s == QLatin1String("probing") || s == QLatin1String("paused")) {
                active = true;
                break;
            }
        }
        if (!active)
            setTransferPanelVisible(false);
    });

    // M6: idempotent HKCU capability registration on the default profile only;
    // scratch/test profiles (--config-dir) never touch the user's registry.
    refreshDefaultBrowser();
    if (!probeMode && m_options.defaultProfile && !m_isChild) {
        tb::DefaultBrowser db;
        const tb::DefaultBrowserProbe pr =
            db.probe(tb::DefaultBrowser::exePath(), m_takeoverHtml);
        const bool needs = !pr.urlProgIdExists || !pr.urlCommandMatches || !pr.htmlProgIdExists
            || !pr.htmlCommandMatches || !pr.pdfProgIdExists || !pr.pdfCommandMatches
            || !pr.capabilitiesExists || !pr.registeredAppExists
            || pr.htmlAssociationDeclared != m_takeoverHtml
            || !pr.pdfAssociationDeclared;
        if (needs) {
            QString err;
            if (!db.registerCapabilities(tb::DefaultBrowser::exePath(), m_takeoverHtml, &err))
                qWarning().noquote() << "Breezer: assoc register:" << err;
            refreshDefaultBrowser();
        }
    }
    if (m_store && m_store->isOpen()) {
        const QHash<QString, QString> storedFavicons = m_store->favicons(500);
        for (auto it = storedFavicons.constBegin(); it != storedFavicons.constEnd(); ++it) {
            const QString rounded = tb::roundFaviconDataUri(it.value());
            m_favicons.insert(it.key(), rounded);
            if (rounded != it.value())
                m_store->setFavicon(it.key(), rounded);
        }
    }

    // ---- download manager (M4): process-wide queue + concurrency ----
    if (!g_downloadManager) {
        g_downloadManager = new tb::DownloadManager(qApp);
        QObject::connect(g_downloadManager, &tb::DownloadManager::taskEvent, qApp,
                         [](const QJsonObject &ev) {
                             for (const QPointer<ShellController> &w : g_windows) {
                                 if (w)
                                     w->onDownloadEvent(ev);
                             }
                         });
    }
    g_downloadManager->setConcurrency(m_downloadConcurrency);
    g_downloadManager->setDefaultStreams(m_downloadStreams);
    if (g_store && g_store->isOpen())
        g_store->markUnfinishedDownloadsPaused();
    if (!m_isChild)
        loadStoredDownloads();

    // ---- routing rules / proxy (M3) ----
    if (!g_routeRules) {
        g_routeRules = QSharedPointer<tb::RouteRules>::create();
        QString routeError;
        if (!g_routeRules->load(QDir(m_options.configDir).filePath(QStringLiteral("routing.json")),
                                &routeError))
            qWarning().noquote() << "Breezer: routing.json:" << routeError;
        g_routeRules->setEnabled(m_routingEnabled);
    }
    setupRouteWatcher(false);
    m_activeProxy = m_proxy;
    m_suggestProvider = new tb::SuggestProvider(this);
    m_suggestProvider->setProxySettings(m_activeProxy);
    m_suggestProvider->setEnabled(m_searchSuggestions);
    if (!m_options.suggestEndpointBase.trimmed().isEmpty())
        m_suggestProvider->setEndpointBaseOverride(QUrl(m_options.suggestEndpointBase.trimmed()));
    // High-resolution favicons: WebView2's own GetFavicon returns 16x16 only,
    // so fetch declared apple-touch/icon sources (or homepage fallbacks).
    m_faviconFetcher = new tb::FaviconFetcher(this);
    m_faviconFetcher->setProxySettings(m_activeProxy);
    connect(m_faviconFetcher, &tb::FaviconFetcher::fetched, this,
            [this](const QString &host, const QString &dataUri) {
                if (dataUri.isEmpty() || host.isEmpty())
                    return;
                const int newDim = tb::faviconPixelDimension(dataUri);
                if (newDim <= tb::faviconPixelDimension(m_favicons.value(host)))
                    return;
                m_favicons.insert(host, dataUri);
                if (m_store && m_store->isOpen())
                    m_store->setFavicon(host, dataUri);
                for (Tab &t : m_tabs) {
                    if (t.internal.isEmpty()
                        && QUrl(t.url).host().toLower() == host)
                        t.favicon = dataUri;
                }
                emit tabsChanged();
                emit bookmarksChanged();
                emit historyStoreChanged();
            });
    connect(m_suggestProvider, &tb::SuggestProvider::suggestionsReady, this,
            [this](const QString &engine, const QString &query, const QStringList &items) {
                if (!m_searchSuggestions || items.isEmpty())
                    return;
                QVariantList rows;
                const QString subtitle =
                    tb::suggestEngineLabel(engine) + QStringLiteral(" 建议");
                for (const QString &term : items) {
                    QVariantMap m;
                    m.insert(QStringLiteral("kind"), QStringLiteral("suggest"));
                    m.insert(QStringLiteral("title"), term);
                    m.insert(QStringLiteral("url"), tb::searchUrl(term, engine));
                    m.insert(QStringLiteral("subtitle"), subtitle);
                    m.insert(QStringLiteral("tabIndex"), -1);
                    rows.append(m);
                }
                emit omniboxSuggestionsUpdated(query, rows);
            });
    if (!m_options.openPath.isEmpty()) {
        const QString localUrl = ensureLocalServerUrl(m_options.openPath);
        if (!localUrl.isEmpty())
            m_options.initialUrl = localUrl;
    }
    // Restore the previous session when launching fresh (not probes, no URL).
    QVector<QJsonObject> otherWindows;
    if (!m_isChild && m_options.initialUrl.isEmpty() && m_options.restoreUrls.isEmpty()
        && m_options.extraTabs.isEmpty() && !probeMode && m_restoreSession) {
        loadSessionInto(&m_options, &otherWindows);
    }
    m_qml = new QQmlApplicationEngine(this);
    m_qml->rootContext()->setContextProperty(QStringLiteral("browser"), this);
    m_qml->loadFromModule(QStringLiteral("Breezer"), QStringLiteral("BrowserWindow"));
    if (m_qml->rootObjects().isEmpty()) {
        qWarning() << "Breezer: failed to load BrowserWindow.qml";
        return false;
    }
    for (QObject *obj : m_qml->rootObjects()) {
        auto *w = qobject_cast<QQuickWindow *>(obj);
        if (w && w->objectName() == QStringLiteral("browserWindow")) {
            m_window = w;
            break;
        }
    }
    if (!m_window)
        m_window = qobject_cast<QQuickWindow *>(m_qml->rootObjects().constFirst());
    if (!m_window) {
        qWarning() << "Breezer: root object is not a QQuickWindow";
        return false;
    }
    m_window->setIcon(QIcon(QStringLiteral(":/icons/breezer.ico")));

    // ---- initial window geometry ----
    QRect geom;
    bool maximized = false;
    if (m_options.hasRestoreGeometry && m_options.restoreGeometry.isValid()) {
        geom = clampGeometryToScreen(m_options.restoreGeometry);
        maximized = m_options.restoreMaximized;
    } else {
        const QString saved = m_settings->value(QStringLiteral("window.geometry")).toString();
        const QStringList parts = saved.split(QLatin1Char(','));
        if (parts.size() == 4) {
            geom = QRect(parts[0].toInt(), parts[1].toInt(), parts[2].toInt(), parts[3].toInt());
            geom = clampGeometryToScreen(geom);
        }
        maximized = m_settings->value(QStringLiteral("window.maximized"), false).toBool();
    }
    if (!geom.isValid()) {
        QScreen *screen = QGuiApplication::primaryScreen();
        const QRect avail = screen ? screen->availableGeometry() : QRect(0, 0, 1920, 1080);
        const int w = qMin(1280, avail.width());
        const int h = qMin(820, avail.height());
        geom = QRect(avail.x() + (avail.width() - w) / 2,
                     avail.y() + (avail.height() - h) / 2, w, h);
    }
    m_window->setGeometry(geom);
    m_normalGeometry = geom;
    m_window->setProperty("normalGeometry", QRectF(geom));
    if (maximized) {
        QScreen *targetScreen = QGuiApplication::screenAt(geom.center());
        if (!targetScreen)
            targetScreen = QGuiApplication::primaryScreen();
        const QRect avail = targetScreen ? targetScreen->availableGeometry() : geom;
        m_window->setGeometry(avail);
        m_window->setProperty("maximized", true);
    }
    const HWND hwnd = reinterpret_cast<HWND>(m_window->winId());
    // QML surface draws the 28px corner (same as Tender FileWindow); disable
    // DWM's own 8px rounding and border so no second outline appears.
    const DWORD cornerPref = 1; // DWMWCP_DONOTROUND
    DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &cornerPref,
                          sizeof(cornerPref));
    const DWORD borderColor = 0xFFFFFFFE; // DWMWA_COLOR_NONE
    DwmSetWindowAttribute(hwnd, 34 /* DWMWA_BORDER_COLOR */, &borderColor, sizeof(borderColor));
    enableNativeSnapStyles(hwnd);
    // Link drag & drop: take over the top-level HWND as an OLE drop target so
    // releasing a dragged link over the tab strip opens a new tab.
    RevokeDragDrop(hwnd);
    {
        auto *dropTarget = new LinkDropTarget(this);
        if (SUCCEEDED(RegisterDragDrop(hwnd, dropTarget)))
            m_dropTarget = dropTarget;
        else
            dropTarget->Release();
    }
    connect(m_window, &QQuickWindow::screenChanged, this, [this](QScreen *) {
        applyBounds();
        applyWindowRegion();
    });
    // QML chrome (omnibox, find bar, dialog fields) getting active focus is
    // not enough for typing: the WebView2 child HWND lives in another process
    // and keeps Win32 keyboard focus, so keystrokes (typing, Ctrl+A, Ctrl+C)
    // still land in the page after clicking the omnibox or pressing Ctrl+L.
    // Pull native focus back to our top-level HWND whenever a chrome item is
    // the active focus item.
    connect(m_window, &QQuickWindow::activeFocusItemChanged, this, [this]() {
        if (!m_window)
            return;
        QQuickItem *item = m_window->activeFocusItem();
        if (!item || item == m_window->contentItem())
            return;
        if (HWND hwnd = reinterpret_cast<HWND>(m_window->winId())) {
            if (!m_window->isActive())
                m_window->requestActivate();
            if (GetFocus() != hwnd)
                SetFocus(hwnd);
        }
    });
    connect(m_window, &QWindow::activeChanged, this, [this]() {
        if (!m_window || !m_window->isActive())
            return;
        refreshDefaultBrowser();
        // Alt-Tab / taskbar activation hands OS focus back to the top-level Qt
        // window rather than the WebView2 child HWND, leaving the page deaf to
        // keys (e.g. Space pausing a video) until the user clicks it. Refocus
        // the active web tab unless QML chrome (omnibox / find bar / dialog)
        // owns focus; 0ms + 60ms because Qt may reassert window focus after the
        // activation events settle.
        if (chromeOwnsFocus())
            return;
        QTimer::singleShot(0, this, [this]() { refocusActiveContentOnActivate(); });
        QTimer::singleShot(60, this, [this]() { refocusActiveContentOnActivate(); });
    });
    connect(m_window, &QQuickWindow::widthChanged, this, [this](int) {
        if (m_window && !(m_window->windowStates()
                          & (Qt::WindowMaximized | Qt::WindowFullScreen))
            && !m_window->property("maximized").toBool()
            && !m_window->property("snapped").toBool()
            && !m_window->property("maxAnimating").toBool())
            m_normalGeometry = m_window->geometry();
        applyBounds();
        applyWindowRegion();
    });
    connect(m_window, &QQuickWindow::heightChanged, this, [this](int) {
        if (m_window && !(m_window->windowStates()
                          & (Qt::WindowMaximized | Qt::WindowFullScreen))
            && !m_window->property("maximized").toBool()
            && !m_window->property("snapped").toBool()
            && !m_window->property("maxAnimating").toBool())
            m_normalGeometry = m_window->geometry();
        applyBounds();
        applyWindowRegion();
    });
    connect(m_window, &QQuickWindow::windowStateChanged, this, [this](Qt::WindowState s) {
        applyWindowRegion();
        const bool fs = s == Qt::WindowFullScreen;
        if (fs != m_fullScreen) {
            m_fullScreen = fs;
            emit fullScreenChanged();
        }
    });
    connect(m_window, &QQuickWindow::closing, this, [this](QQuickCloseEvent *) {
        onWindowClosing();
    });
    applyWindowRegion();

    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this,
            [this](Qt::ColorScheme) {
                if (m_themeMode == QLatin1String("system")) {
                    applyEngineBackgroundColor();
                    emit settingsChanged();
                }
            });

    g_windows.append(this);
    if (!g_closeFilter) {
        g_closeFilter = new CloseEventFilter();
        qApp->installNativeEventFilter(g_closeFilter);
    }

    // ---- initial tabs ----
    if (!m_options.restoreUrls.isEmpty()) {
        applyRestoredTabs(m_options.restoreUrls, m_options.restoreActiveIndex);
    } else {
        QString target = m_options.initialUrl;
        if (!m_options.routeProbeFile.isEmpty()) {
            m_pendingRouteProbe = true;
            m_pendingRouteHost = m_options.routeHost;
            m_pendingRouteDir = m_options.routeDir;
            target = QStringLiteral("http://%1/index.html").arg(m_options.routeHost);
        }
        if (m_options.downloadTest) {
            m_pendingDownloadProbe = true;
            m_pendingDownloadOutDir = m_options.downloadOutDir;
            target = m_options.initialUrl;
        }
        if (probeMode && target.isEmpty())
            target = QStringLiteral("about:blank");

        if (target.isEmpty()) {
            Tab t;
            t.id = m_nextTabId++;
            t.internal = QStringLiteral("newtab");
            t.title = pageTitle(t.internal);
            m_tabs.append(t);
            m_activeIndex = 0;
            updateVisibility();
            syncActive(true);
        } else {
            const QString page = tb::internalPageFromUrl(target);
            if (isOpenableInternalPage(page)) {
                Tab t;
                t.id = m_nextTabId++;
                t.internal = page;
                t.url = tb::internalUrlForPage(page);
                t.title = pageTitle(page);
                m_tabs.append(t);
                m_activeIndex = 0;
                updateVisibility();
                syncActive(true);
            } else {
                Tab t;
                t.id = m_nextTabId++;
                t.url = target;
                t.title = titleForUrl(target);
                m_tabs.append(t);
                m_activeIndex = 0;
                Tab &added = m_tabs.last();
                WebView2Engine *engine = ensureEngine(added);
                if (engine)
                    engine->navigate(target);
                updateVisibility();
                syncActive(true);
            }
        }
    }
    applyBounds();

    for (const QString &extra : m_options.extraTabs)
        newTab(extra);

    // The QML root starts hidden so geometry, title and initial tab state are
    // ready before the window first appears (no 0,0 blank flash while QML
    // constructs, which used to take ~1s on this box).
    m_window->show();
    // Warm the WebView2 environment once the window's first frame is on
    // screen, so the first navigation away from a new-tab page does not pay
    // the whole environment startup cost. The window reveal itself stays as
    // fast as before (no WebView2 work blocks the first frame).
    if (!probeMode) {
        connect(m_window, &QQuickWindow::afterFrameEnd, this, [this]() {
            // afterFrameEnd is emitted from the render thread; create the
            // WebView2 environment/controller on the GUI thread where COM is
            // initialized, once the window is already on screen (§27 still
            // keeps launch-to-first-frame free of WebView2 work).
            QTimer::singleShot(0, this, [this]() {
                QTimer::singleShot(120, this, [this]() { warmUpActiveEngine(); });
            });
        }, Qt::SingleShotConnection);
    }
    if (windowAnimationsEnabled() && !m_reducedMotion) {
        QPointer<QQuickWindow> winPtr = m_window;
        QTimer::singleShot(0, this, [winPtr]() {
            if (winPtr)
                QMetaObject::invokeMethod(winPtr, "playOpenAnimation");
        });
    }
    const Tab *initialTab = activeTab();
    if (initialTab && (initialTab->internal == QLatin1String("settings")
                       || initialTab->internal == QLatin1String("diagnostics")))
        ensureWebView2Env();

    // Additional windows from session restore.
    for (const QJsonObject &w : otherWindows) {
        QStringList urls;
        for (const QJsonValue &v : w.value(QStringLiteral("tabs")).toArray()) {
            const QJsonObject t = v.toObject();
            QString u = t.value(QStringLiteral("url")).toString();
            if (u.isEmpty() && t.value(QStringLiteral("internal")).toString() == QLatin1String("newtab"))
                u = QStringLiteral("breezer://newtab");
            if (!u.isEmpty())
                urls.append(u);
        }
        QRect g;
        if (w.contains(QStringLiteral("geometry"))) {
            const QJsonArray a = w.value(QStringLiteral("geometry")).toArray();
            if (a.size() == 4)
                g = QRect(a[0].toInt(), a[1].toInt(), a[2].toInt(), a[3].toInt());
        }
        openNewWindowInternal(QString(), g, w.value(QStringLiteral("maximized")).toBool(),
                              urls, w.value(QStringLiteral("active")).toInt());
    }

    if (m_options.quitAfterMs > 0) {
        QTimer::singleShot(m_options.quitAfterMs, this, [this]() { finishAndQuit(); });
    }
    if (!m_options.grabFile.isEmpty()) {
        QTimer::singleShot(m_options.grabDelayMs, this, [this]() { runGrab(); });
    }
    if (!m_options.tabsProbeFile.isEmpty()) {
        QTimer::singleShot(qMax(500, m_options.tabsProbeDelayMs), this,
                           [this]() { runTabsProbe(); });
    }
    if (!probeMode) {
        // Stored favicons from older builds are 16x16 from WebView2; refresh
        // the ones shown on the new-tab page once the window is up.
        QTimer::singleShot(1200, this, [this]() { upgradeTopSiteFavicons(); });
    }
    return true;
}

void ShellController::shutdown()
{
    if (m_shutdown)
        return;
    m_shutdown = true;
    hideSnapAssist(false);
    if (m_suggestProvider)
        m_suggestProvider->cancel();
    if (m_faviconFetcher)
        m_faviconFetcher->cancelAll();
    if (m_pickerPending) {
        m_pickerPending = false;
        if (m_tenderPicker)
            m_tenderPicker->cancel();
    }
    cancelPendingWebFile();
    for (const PendingWebFileRequest &req : m_webFileQueue) {
        if (req.engine && !req.inputId.isEmpty())
            req.engine->cancelFileInput(req.inputId);
    }
    m_webFileQueue.clear();
    if (m_dropTarget) {
        if (m_window)
            RevokeDragDrop(reinterpret_cast<HWND>(m_window->winId()));
        static_cast<IDropTarget *>(m_dropTarget)->Release();
        m_dropTarget = nullptr;
    }
    for (Tab &t : m_tabs) {
        if (t.engine) {
            t.engine->close();
            t.engine = nullptr;
        }
    }
    if (m_window && !m_closing)
        m_window->hide();
}

// ---------------------------------------------------------------------------
// Tabs / engine
// ---------------------------------------------------------------------------

ShellController::Tab *ShellController::activeTab()
{
    if (m_activeIndex < 0 || m_activeIndex >= m_tabs.size())
        return nullptr;
    return &m_tabs[m_activeIndex];
}

const ShellController::Tab *ShellController::activeTab() const
{
    if (m_activeIndex < 0 || m_activeIndex >= m_tabs.size())
        return nullptr;
    return &m_tabs[m_activeIndex];
}

bool ShellController::ensureWebView2Env()
{
    if (!g_env) {
        g_env = new WebView2Env(qApp);
        QStringList envArgs = m_options.browserArguments;
        if (!hasCliProxyArgs(envArgs))
            envArgs << m_proxy.browserArguments();
        g_env->initialize(m_options.userDataDir, envArgs);
    }
    if (m_env != g_env) {
        m_env = g_env;
        connect(m_env, &WebView2Env::ready, this, [this]() {
            if (!m_env)
                return;
            m_webView2Version = m_env->runtimeVersion();
            emit webView2VersionChanged();
            applyBounds();
        });
        connect(m_env, &WebView2Env::failed, this, [this](const QString &message) {
            qWarning().noquote() << "Breezer engine error:" << message;
        });
        if (m_env->isReady()) {
            m_webView2Version = m_env->runtimeVersion();
            emit webView2VersionChanged();
        }
    }
    return m_env != nullptr;
}

ShellController::Tab *ShellController::tabById(int id)
{
    for (Tab &t : m_tabs) {
        if (t.id == id)
            return &t;
    }
    return nullptr;
}

WebView2Engine *ShellController::activeEngine() const
{
    const Tab *t = activeTab();
    return t ? t->engine : nullptr;
}

WebView2Engine *ShellController::ensureEngine(Tab &tab)
{
    if (tab.engine)
        return tab.engine;
    if (!ensureWebView2Env() || !m_window)
        return nullptr;

    auto *engine = new WebView2Engine(m_env, this);
    const int tabId = tab.id;
    if (m_pendingRouteProbe) {
        engine->configureRouteProbe(m_pendingRouteHost, m_pendingRouteDir);
        m_pendingRouteProbe = false;
    }
    if (g_routeRules)
        engine->setRouteConfig(*g_routeRules);
    engine->setProxySettings(m_activeProxy);
    const QString dlDir = m_pendingDownloadProbe ? m_pendingDownloadOutDir : m_downloadDir;
    if (!dlDir.isEmpty())
        engine->setDownloadDir(dlDir);
    engine->setDownloadConfig(m_downloadSegmented, m_downloadStreams);
    if (m_pendingDownloadProbe)
        m_pendingDownloadProbe = false;
    connect(engine, &BrowserEngine::segmentedDownloadRequested, this,
            [this](const QJsonObject &job) { startSegmentedJob(job); });

    engine->setAcceleratorHandler([this](int vk, int mods) { return handleVirtualKey(vk, mods); });
    engine->setSuspendDelayMs(m_options.suspendDelayMs);
    if (!m_pendingCookies.isEmpty()) {
        engine->addCookies(m_pendingCookies);
        m_pendingCookies.clear();
    }
    connect(engine, &BrowserEngine::routeHit, this, &ShellController::onRouteHit);
    connect(engine, &BrowserEngine::internalNavigationRequested, this,
            [this, tabId](const QString &url) {
                const QString page = tb::internalPageFromUrl(url);
                if (page.isEmpty())
                    return;
                Tab *t = tabById(tabId);
                if (t && t == activeTab()) {
                    openInternal(page);
                } else if (t) {
                    if (t->internal != page)
                        pushInternalHistory(*t, page);
                    applyInternalPageState(*t, page);
                    emit tabsChanged();
                    scheduleSessionSave();
                }
            });

    connect(engine, &BrowserEngine::urlChanged, this, [this, tabId](const QString &u) {
        Tab *t = tabById(tabId);
        if (!t)
            return;
        if (!t->internal.isEmpty()) {
            // The hidden WebView2 navigated underneath an internal page;
            // keep the web snapshot in history current without clobbering
            // the internal page's URL/title.
            updateWebHistoryEntry(*t, u, QString());
            return;
        }
        t->url = u;
        if (!u.isEmpty()) {
            if (t->title.isEmpty() || t->title == t->url) {
                const QString lp = localFilePath(u);
                t->title = !lp.isEmpty() ? QFileInfo(lp).fileName() : titleForUrl(u);
            }
            applySavedZoom(*t);
        }
        if (!t->history.isEmpty() && t->historyIndex >= 0
            && t->historyIndex < t->history.size()
            && t->history.at(t->historyIndex).internal.isEmpty()) {
            Tab::HistoryEntry &e = t->history[t->historyIndex];
            if (e.url != u) {
                // A new web navigation invalidates forward entries (including
                // internal pages that were forward of this page).
                if (t->historyIndex + 1 < t->history.size())
                    t->history.resize(t->historyIndex + 1);
                e.url = u;
                e.title = t->title;
            }
        } else {
            syncWebHistoryEntry(*t);
        }
        emit tabsChanged();
        if (t == activeTab()) {
            emit urlChanged();
            emit bookmarksChanged();
        }
        scheduleSessionSave();
    });
    connect(engine, &BrowserEngine::titleChanged, this, [this, tabId](const QString &tt) {
        Tab *t = tabById(tabId);
        if (!t)
            return;
        if (!t->internal.isEmpty()) {
            updateWebHistoryEntry(*t, QString(), tt);
            return;
        }
        t->title = tt.isEmpty() ? titleForUrl(t->url) : tt;
        if (!t->history.isEmpty() && t->historyIndex >= 0
            && t->historyIndex < t->history.size()
            && t->history.at(t->historyIndex).internal.isEmpty())
            t->history[t->historyIndex].title = t->title;
        emit tabsChanged();
        if (t == activeTab())
            emit titleChanged();
        scheduleSessionSave();
    });
    connect(engine, &BrowserEngine::loadingChanged, this, [this, tabId](bool loading) {
        Tab *t = tabById(tabId);
        if (!t)
            return;
        t->loading = loading;
        emit tabsChanged();
        if (t == activeTab())
            emit loadingChanged();
    });
    connect(engine, &BrowserEngine::historyChanged, this,
            [this, tabId](bool back, bool forward) {
                Tab *t = tabById(tabId);
                if (!t)
                    return;
                t->canGoBack = back;
                t->canGoForward = forward;
                if (t == activeTab())
                    emit historyChanged();
            });
    connect(engine, &BrowserEngine::navigationStarted, this, [this, tabId](const QString &) {
        Tab *t = tabById(tabId);
        if (!t)
            return;
        // A new navigation invalidates any pending status-0 failure timer from
        // the previous navigation.
        ++t->navGeneration;
    });
    connect(engine, &BrowserEngine::navigationCompleted, this,
            [this, tabId](bool ok, int status, const QString &error) {
                Q_UNUSED(error);
                Tab *t = tabById(tabId);
                if (!t)
                    return;
                const int generation = ++t->navGeneration;
                t->navEvents.append(QStringLiteral("%1:%2:%3")
                                        .arg(ok ? 1 : 0)
                                        .arg(status)
                                        .arg(t->url));
                while (t->navEvents.size() > 12)
                    t->navEvents.removeFirst();
                if (ok && t->internal.isEmpty()) {
                    recordHistoryVisit(*t);
                    maybeAutoFillPassword(*t);
                    applySavedZoom(*t);
                }
                if (!ok && tb::shouldShowErrorPage(status)
                    && t->internal != QLatin1String("error")) {
                    if (status == 0) {
                        // A cancelled initial/blank navigation also reports 0;
                        // wait briefly for the real WebErrorStatus (9/12/13…)
                        // before falling back to the generic error page.
                        QTimer::singleShot(650, this, [this, tabId, generation]() {
                            Tab *tab = tabById(tabId);
                            if (!tab || tab->navGeneration != generation)
                                return;
                            if (tab->internal.isEmpty() && !tab->url.isEmpty())
                                setErrorForTab(*tab, 0);
                        });
                    } else {
                        setErrorForTab(*t, status);
                    }
                }
                if (t != activeTab())
                    return;
                m_lastNavSuccess = ok;
                m_lastNavError = status;
                scheduleProbeAfterNavigation();
                scheduleSessionSave();
            });
    connect(engine, &BrowserEngine::zoomChanged, this, [this, tabId](qreal factor) {
        Tab *t = tabById(tabId);
        if (!t)
            return;
        if (m_zoomApplyInProgress) {
            // Our own applyZoomPercent/applySavedZoom call; trust it.
            t->zoom = factor;
            if (t == activeTab())
                emit zoomChanged();
            return;
        }
        const QString host = QUrl(t->url).host().toLower();
        if (m_store && t->internal.isEmpty() && !host.isEmpty()) {
            const qreal stored = m_store->zoomForHost(host);
            if (!qFuzzyCompare(stored, factor) && !qFuzzyCompare(stored, 1.0)) {
                // WebView2 reset the zoom on navigation (its per-origin map is
                // its own); re-assert the persisted Breezer preference.
                t->zoom = stored;
                t->zoomHost = host;
                if (t->engine) {
                    m_zoomApplyInProgress = true;
                    t->engine->setZoom(stored);
                    m_zoomApplyInProgress = false;
                }
                if (t == activeTab())
                    emit zoomChanged();
                return;
            }
        }
        t->zoom = factor;
        if (t == activeTab())
            emit zoomChanged();
    });
    connect(engine, &BrowserEngine::contextMenuRequested, this,
            [this, tabId](const QJsonObject &info) {
                Tab *t = tabById(tabId);
                if (!t || t != activeTab() || !m_window)
                    return;
                const QPoint origin = m_window->position()
                    + QPoint(qRound(m_contentLogical.x()), qRound(m_contentLogical.y()));
                m_contextMenuX = origin.x() + info.value(QStringLiteral("x")).toInt();
                m_contextMenuY = origin.y() + info.value(QStringLiteral("y")).toInt();
                QJsonObject menuInfo = info;
                const QString selectedUrl =
                    tb::urlFromSelectedText(info.value(QStringLiteral("selectedText")).toString());
                if (!selectedUrl.isEmpty())
                    menuInfo.insert(QStringLiteral("selectedUrl"), selectedUrl);
                m_contextMenuInfo = menuInfo.toVariantMap();
                m_contextMenuVisible = true;
                emit contextMenuChanged();
            });
    connect(engine, &BrowserEngine::contentLeftEdgeHoverChanged, this,
            [this, tabId](bool nearLeft) {
                Tab *t = tabById(tabId);
                if (!t || t != activeTab())
                    return;
                updateContentEdgeHover(nearLeft);
            });
    connect(engine, &BrowserEngine::fileInputRequested, this,
            [this, tabId, engine](const QString &inputId, bool multiple,
                                  const QString &accept) {
                onFileInputRequested(tabId, engine, inputId, multiple, accept);
            });
    connect(engine, &BrowserEngine::newWindowRequested, this,
            [this](const QString &newUrl, bool userInitiated, bool prefersWindow) {
                if (newUrl.isEmpty())
                    return;
                if (!userInitiated) {
                    showStatus(QStringLiteral("已阻止弹窗"));
                    return;
                }
                if (prefersWindow)
                    newWindow(newUrl);
                else
                    newTab(newUrl);
            });
    connect(engine, &BrowserEngine::permissionRequested, this,
            [this, engine](int requestId, const QString &uri, int kind, bool) {
                const QString origin = tb::permissionOrigin(uri);
                const int decision = m_store ? m_store->permissionDecision(origin, kind) : 0;
                if (decision == 1) {
                    engine->resolvePermission(requestId, true);
                    return;
                }
                if (decision == 2) {
                    engine->resolvePermission(requestId, false);
                    return;
                }
                PendingPermission p;
                p.engine = engine;
                p.requestId = requestId;
                p.origin = origin;
                p.kind = kind;
                m_permQueue.append(p);
                processNextPermission();
            });
    connect(engine, &BrowserEngine::externalProtocolRequested, this,
            [this](const QString &url, const QString &scheme) {
                if (!tb::isSafeExternalUrl(url)) {
                    showStatus(QStringLiteral("已阻止该外部协议"));
                    return;
                }
                const QString pref = m_settings
                    ? m_settings->value(QStringLiteral("protocol.") + scheme.toLower()).toString()
                    : QString();
                if (pref == QLatin1String("allow")) {
                    shellOpenExternal(url);
                    return;
                }
                if (pref == QLatin1String("deny"))
                    return;
                PendingExternal e;
                e.url = url;
                e.scheme = scheme.toLower();
                m_externalQueue.append(e);
                processNextExternal();
            });
    connect(engine, &BrowserEngine::processFailed, this, [this, tabId](int) {
        Tab *t = tabById(tabId);
        if (!t)
            return;
        setCrashForTab(*t);
        if (t == activeTab())
            emit errorChanged();
    });
    connect(engine, &BrowserEngine::findResultChanged, this,
            [this, tabId](int count, int active) {
                Tab *t = tabById(tabId);
                if (!t || t != activeTab())
                    return;
                m_findMatchCount = count;
                m_findActiveIndex = active;
                emit findChanged();
            });
    connect(engine, &BrowserEngine::suspendedChanged, this, [this, tabId](bool suspended) {
        Tab *t = tabById(tabId);
        if (!t)
            return;
        t->suspended = suspended;
        emit tabsChanged();
    });
    connect(engine, &BrowserEngine::audioPlayingChanged, this, [this, tabId](bool playing) {
        Tab *t = tabById(tabId);
        if (t)
            t->playingAudio = playing;
    });
    connect(engine, &BrowserEngine::faviconChanged, this, [this, tabId](const QString &rawDataUri) {
        Tab *t = tabById(tabId);
        if (!t || rawDataUri.isEmpty())
            return;
        const QString dataUri = tb::roundFaviconDataUri(rawDataUri);
        const QString host = QUrl(t->url).host().toLower();
        const QString existing = m_favicons.value(host);
        const int newDim = tb::faviconPixelDimension(dataUri);
        if (existing.isEmpty() || newDim >= tb::faviconPixelDimension(existing)) {
            t->favicon = dataUri;
            if (!host.isEmpty() && existing != dataUri) {
                m_favicons.insert(host, dataUri);
                if (m_store && m_store->isOpen())
                    m_store->setFavicon(host, dataUri);
            }
        } else {
            // Do not let WebView2's 16x16 GetFavicon downgrade a sharp icon.
            t->favicon = existing;
        }
        emit tabsChanged();
        if (!host.isEmpty()) {
            emit bookmarksChanged();
            emit historyStoreChanged();
            if (tb::faviconIsLowRes(m_favicons.value(host)))
                requestHighResFavicon(tabId, host, t->url);
        }
    });
    connect(engine, &BrowserEngine::fullScreenChanged, this, [this, tabId](bool full) {
        Tab *t = tabById(tabId);
        if (!t || t != activeTab())
            return;
        m_htmlFullScreen = full;
        setFullScreenInternal(full);
    });
    connect(engine, &BrowserEngine::contentFocused, this,
            [this]() { emit chromeDismissRequested(); }, Qt::DirectConnection);
    connect(engine, &WebView2Engine::downloadEvent, this, &ShellController::onDownloadEvent);
    connect(engine, &BrowserEngine::failed, this, [this, tabId](const QString &message) {
        qWarning().noquote() << "Breezer engine error:" << message;
        Tab *t = tabById(tabId);
        if (!t || !t->internal.isEmpty())
            return;
        t->errorTitle = QStringLiteral("页面加载失败");
        t->errorDetail = message;
        t->errorCode = -2;
        t->errorUrl = t->url;
        t->errorCrashed = false;
        t->errorProxy = false;
        t->loading = false;
        t->internal = QStringLiteral("error");
        t->title = t->errorTitle;
        emit tabsChanged();
        if (t == activeTab()) {
            updateVisibility();
            applyBounds();
            emit activePageChanged();
            emit titleChanged();
            emit loadingChanged();
            emit errorChanged();
        }
    });

    connect(engine, &BrowserEngine::ready, this, [this, tabId]() {
        Tab *t = tabById(tabId);
        if (!t)
            return;
        t->engineReady = true;
        if (t == activeTab()) {
            updateVisibility();
            emit activePageChanged();
        }
    });

    tab.engine = engine;
    applyEngineBackgroundColor();
    engine->initialize(reinterpret_cast<void *>(m_window->winId()));
    return engine;
}

void ShellController::applyBounds()
{
    if (!m_window)
        return;
    const qreal dpr = m_window->devicePixelRatio();
    const QRect physical = tb::logicalToPhysical(m_contentLogical, dpr);
    for (Tab &t : m_tabs) {
        if (t.engine)
            t.engine->setBounds(physical, dpr);
    }
}

void ShellController::applyEngineBackgroundColor()
{
    // Expressive.surface: avoids a white frame when the WebView2 child is
    // first revealed after the loading fallback.
    const QColor bg = darkTheme() ? QColor(QStringLiteral("#141218"))
                                  : QColor(QStringLiteral("#FEF7FF"));
    for (Tab &t : m_tabs) {
        if (t.engine)
            t.engine->setBackgroundColor(bg);
    }
    if (m_diagEngine)
        m_diagEngine->setBackgroundColor(bg);
}

void ShellController::updateContentEdgeHover(bool nearLeft)
{
    if (m_contentEdgeHover == nearLeft)
        return;
    m_contentEdgeHover = nearLeft;
    emit contentEdgeHoverChanged();
}

void ShellController::applyWindowRegion()
{
    if (!m_window)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(m_window->winId());
    if (!hwnd)
        return;
    const bool maximized = (m_window->windowStates() & Qt::WindowMaximized) != 0;
    const bool fullscreen = m_window->windowStates() & Qt::WindowFullScreen
        || m_window->visibility() == QWindow::FullScreen;
    const bool shellMax = m_window->property("maximized").toBool();
    const bool shellSnapped = m_window->property("snapped").toBool();
    const bool shellFullscreen = m_window->property("fullscreen").toBool();
    if (maximized || fullscreen || shellMax || shellSnapped || shellFullscreen) {
        SetWindowRgn(hwnd, nullptr, TRUE);
        return;
    }
    RECT wr{};
    if (!GetWindowRect(hwnd, &wr))
        return;
    const int w = wr.right - wr.left;
    const int h = wr.bottom - wr.top;
    const int radius = qRound(28.0 * m_window->devicePixelRatio());
    HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, radius * 2, radius * 2);
    if (!rgn)
        return;
    // The WebView2 child HWND does not know about QML's rounded surface; the
    // window region clips every child (content included) to the 28px corner.
    if (!SetWindowRgn(hwnd, rgn, TRUE))
        DeleteObject(rgn);
}

void ShellController::updateVisibility()
{
    for (int i = 0; i < m_tabs.size(); ++i) {
        Tab &t = m_tabs[i];
        if (!t.engine)
            continue;
        const bool show = (i == m_activeIndex) && t.internal.isEmpty() && t.engineReady;
        t.engine->setVisible(show);
    }
}

void ShellController::updateContentGeometry(qreal x, qreal y, qreal w, qreal h)
{
    m_contentLogical = QRectF(x, y, w, h);
    applyBounds();
}

void ShellController::refreshWindowFrame()
{
    applyBounds();
    applyWindowRegion();
}

QRect ShellController::screenAvailableGeometry(int x, int y) const
{
    QScreen *screen = QGuiApplication::screenAt(QPoint(x, y));
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (!screen)
        return QRect(0, 0, 1920, 1080);
    return screen->availableGeometry();
}

void ShellController::syncActive(bool all)
{
    emit tabsChanged();
    scheduleSessionSave();
    if (!all)
        return;
    emit activeTabChanged();
    emit urlChanged();
    emit titleChanged();
    emit loadingChanged();
    emit historyChanged();
    emit zoomChanged();
    emit activePageChanged();
    emit bookmarksChanged();
}

void ShellController::activateTab(Tab &tab)
{
    updateContentEdgeHover(false);
    if (tab.internal.isEmpty() && !tab.url.isEmpty() && tab.url != QLatin1String("about:blank")) {
        if (!tab.engine) {
            WebView2Engine *engine = ensureEngine(tab);
            if (engine) {
                engine->navigate(tab.url);
                applySavedZoom(tab);
            }
        }
    }
}

void ShellController::newTab(const QString &url)
{
    if (m_findVisible && activeEngine())
        activeEngine()->stopFind();
    m_findVisible = false;
    m_findQuery.clear();
    m_findMatchCount = 0;
    emit findChanged();

    Tab t;
    t.id = m_nextTabId++;
    QString localPath;
    const QString target = url.isEmpty() ? QString() : resolveLocalUrl(url, &localPath);
    const QString page = target.isEmpty() ? QString() : tb::internalPageFromUrl(target);
    if (!target.isEmpty() && isOpenableInternalPage(page)) {
        t.internal = page;
        t.url = target;
        t.title = pageTitle(page);
    } else if (url.isEmpty()) {
        t.internal = QStringLiteral("newtab");
        t.title = pageTitle(t.internal);
    } else {
        t.url = target;
        t.title = !localPath.isEmpty() ? QFileInfo(localPath).fileName() : titleForUrl(target);
    }
    m_tabs.append(t);
    m_activeIndex = m_tabs.size() - 1;
    activateTab(m_tabs.last());
    updateVisibility();
    applyBounds();
    syncActive(true);
    scheduleSessionSave();
}

void ShellController::closeTab(int index)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    if (m_findVisible && activeEngine())
        activeEngine()->stopFind();
    m_findVisible = false;
    m_findQuery.clear();
    m_findMatchCount = 0;
    emit findChanged();

    Tab &t = m_tabs[index];
    if (t.engine) {
        if (t.internal.isEmpty() && !t.url.isEmpty() && t.url != QLatin1String("about:blank")) {
            ClosedTab c;
            c.url = t.url;
            c.title = t.title;
            m_closedTabs.prepend(c);
            while (m_closedTabs.size() > 10)
                m_closedTabs.removeLast();
        }
        t.engine->close();
        t.engine->deleteLater();
        t.engine = nullptr;
    }
    m_tabs.removeAt(index);
    if (m_tabs.isEmpty()) {
        Tab nt;
        nt.id = m_nextTabId++;
        nt.internal = QStringLiteral("newtab");
        nt.title = pageTitle(nt.internal);
        m_tabs.append(nt);
        m_activeIndex = 0;
    } else if (index < m_activeIndex) {
        --m_activeIndex;
    } else if (index == m_activeIndex) {
        m_activeIndex = qMin(index, m_tabs.size() - 1);
    }
    if (m_activeIndex >= 0 && m_activeIndex < m_tabs.size())
        activateTab(m_tabs[m_activeIndex]);
    updateVisibility();
    applyBounds();
    syncActive(true);
    scheduleSessionSave();
}

void ShellController::selectTab(int index)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    if (index == m_activeIndex) {
        syncActive(true);
        return;
    }
    if (m_findVisible && activeEngine())
        activeEngine()->stopFind();
    if (m_findVisible) {
        m_findVisible = false;
        m_findQuery.clear();
        m_findMatchCount = 0;
        emit findChanged();
    }
    m_activeIndex = index;
    activateTab(m_tabs[m_activeIndex]);
    updateVisibility();
    applyBounds();
    syncActive(true);
    scheduleSessionSave();
}

void ShellController::reopenClosedTab()
{
    if (m_closedTabs.isEmpty())
        return;
    const ClosedTab c = m_closedTabs.takeFirst();
    if (c.url.isEmpty()) {
        newTab();
        return;
    }
    newTab(c.url);
}

void ShellController::moveTab(int from, int to)
{
    if (from < 0 || from >= m_tabs.size() || to < 0 || to >= m_tabs.size() || from == to)
        return;
    const int activeId = activeTab() ? activeTab()->id : -1;
    m_tabs.move(from, to);
    if (activeId >= 0) {
        for (int i = 0; i < m_tabs.size(); ++i) {
            if (m_tabs[i].id == activeId) {
                m_activeIndex = i;
                break;
            }
        }
    }
    emit tabsChanged();
    scheduleSessionSave();
}

void ShellController::detachTab(int index, qreal globalX, qreal globalY)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    Tab &t = m_tabs[index];
    if (t.internal == QLatin1String("error") || t.internal == QLatin1String("view-source"))
        return;
    const QString url = t.url;
    const QString internal = t.internal;
    if (t.engine) {
        t.engine->close();
        t.engine->deleteLater();
        t.engine = nullptr;
    }
    m_tabs.removeAt(index);
    if (m_tabs.isEmpty()) {
        Tab nt;
        nt.id = m_nextTabId++;
        nt.internal = QStringLiteral("newtab");
        nt.title = pageTitle(nt.internal);
        m_tabs.append(nt);
        m_activeIndex = 0;
    } else if (index < m_activeIndex) {
        --m_activeIndex;
    } else if (index == m_activeIndex) {
        m_activeIndex = qMin(index, m_tabs.size() - 1);
    }
    if (m_activeIndex >= 0 && m_activeIndex < m_tabs.size())
        activateTab(m_tabs[m_activeIndex]);
    updateVisibility();
    applyBounds();
    syncActive(true);

    const QString detached = internal == QLatin1String("newtab") || url.isEmpty()
        ? QString() : url;
    openNewWindowInternal(detached,
                          QRect(qRound(globalX) - 160, qRound(globalY) - 16, 1280, 820),
                          false);
}

void ShellController::newWindow(const QString &url)
{
    openNewWindowInternal(url, QRect(), false);
}

void ShellController::openNewWindowInternal(const QString &url, const QRect &geometry,
                                            bool maximized, const QStringList &sessionUrls,
                                            int sessionActive)
{
    LaunchOptions opts = m_options;
    opts.compatProbeFile.clear();
    opts.probeFile.clear();
    opts.tabsProbeFile.clear();
    opts.evalFile.clear();
    opts.evalOutFile.clear();
    opts.clickSelector.clear();
    opts.grabFile.clear();
    opts.quitAfterMs = 0;
    opts.routeProbeFile.clear();
    opts.downloadTest = false;
    opts.downloadOutDir.clear();
    opts.downloadJsonFile.clear();
    opts.extraTabs.clear();
    opts.initialUrl = url;
    opts.restoreUrls = sessionUrls;
    opts.restoreActiveIndex = sessionActive;
    opts.hasRestoreGeometry = geometry.isValid();
    opts.restoreGeometry = geometry;
    opts.restoreMaximized = maximized;
    auto *child = new ShellController(opts, qApp);
    child->m_isChild = true;
    if (!child->start())
        child->deleteLater();
}

void ShellController::placeWindow(int x, int y, int w, int h)
{
    if (!m_window)
        return;
    QRect r(x, y, w > 0 ? w : m_window->width(), h > 0 ? h : m_window->height());
    m_window->setGeometry(clampGeometryToScreen(r));
}

// ---------------------------------------------------------------------------
// Navigation
// ---------------------------------------------------------------------------

void ShellController::navigateRequested(const QString &text)
{
    const QString input = text.trimmed();
    if (input.isEmpty())
        return;
    QString searchTerm;
    if (m_store && tb::searchQueryForInput(input, m_searchEngine, &searchTerm))
        m_store->addSearchTerm(searchTerm);
    const QString normalized = tb::normalizeOmniboxInput(input, m_searchEngine);
    if (normalized.isEmpty())
        return;
    const QString page = tb::internalPageFromUrl(normalized);
    if (!page.isEmpty()) {
        openInternal(page);
        return;
    }
    openUrl(normalized);
}

void ShellController::warmUpActiveEngine()
{
    Tab *t = activeTab();
    if (!t || t->engine)
        return;
    // create the WebView2 controller (and with it the browser process) ahead
    // of the first navigation. The engine stays hidden while the active tab
    // is an internal page; once the controller is ready a web tab is shown
    // immediately and paints progressively.
    WebView2Engine *engine = ensureEngine(*t);
    if (!engine)
        return;
    updateVisibility();
    applyBounds();
}

void ShellController::openUrl(const QString &url)
{
    Tab *t = activeTab();
    if (!t || url.isEmpty())
        return;
    QString localPath;
    const QString target = resolveLocalUrl(url, &localPath);
    const QString page = tb::internalPageFromUrl(target);
    if (!page.isEmpty()) {
        openInternal(page);
        return;
    }
    updateContentEdgeHover(false);
    t->internal.clear();
    t->errorTitle.clear();
    t->errorDetail.clear();
    t->errorCrashed = false;
    t->errorCode = 0;
    t->errorProxy = false;
    t->url = target;
    t->title = !localPath.isEmpty() ? QFileInfo(localPath).fileName() : titleForUrl(target);
    t->zoomHost.clear();
    Tab::HistoryEntry entry;
    entry.url = target;
    entry.title = t->title;
    t->history.clear();
    t->history.append(entry);
    t->historyIndex = 0;
    WebView2Engine *engine = ensureEngine(*t);
    updateVisibility();
    applyBounds();
    if (engine)
        engine->navigate(target);
    emit activePageChanged();
    emit tabsChanged();
    emit urlChanged();
    emit titleChanged();
    emit historyChanged();
    emit errorChanged();
}

void ShellController::syncCurrentHistoryEntry(Tab &tab)
{
    if (tab.history.isEmpty() || tab.historyIndex < 0
        || tab.historyIndex >= tab.history.size()
        || tab.history.at(tab.historyIndex).internal != tab.internal) {
        // Fresh tab or out-of-band internal switch (error/view-source):
        // anchor the stack at the page that is actually showing now.
        tab.history.clear();
        Tab::HistoryEntry e;
        e.internal = tab.internal;
        e.url = tab.url;
        e.title = tab.title;
        tab.history.append(e);
        tab.historyIndex = 0;
        return;
    }
    Tab::HistoryEntry &e = tab.history[tab.historyIndex];
    e.url = tab.url;
    e.title = tab.title;
}

void ShellController::pushInternalHistory(Tab &tab, const QString &page)
{
    syncCurrentHistoryEntry(tab);
    // A new navigation drops any forward entries.
    if (tab.historyIndex + 1 < tab.history.size())
        tab.history.resize(tab.historyIndex + 1);
    Tab::HistoryEntry e;
    e.internal = page;
    e.url = page == QLatin1String("newtab") ? QString() : tb::internalUrlForPage(page);
    e.title = pageTitle(page);
    tab.history.append(e);
    tab.historyIndex = tab.history.size() - 1;
}

void ShellController::applyInternalPageState(Tab &tab, const QString &page)
{
    tab.internal = page;
    tab.errorCrashed = false;
    tab.url = page == QLatin1String("newtab") ? QString() : tb::internalUrlForPage(page);
    tab.title = pageTitle(page);
    tab.loading = false;
    if (page == QLatin1String("settings")) {
        refreshDefaultBrowser();
        ensureWebView2Env();
    } else if (page == QLatin1String("diagnostics")) {
        ensureWebView2Env();
    }
}

void ShellController::restoreHistoryEntry(Tab &tab)
{
    if (tab.historyIndex < 0 || tab.historyIndex >= tab.history.size())
        return;
    const Tab::HistoryEntry e = tab.history.at(tab.historyIndex);
    const bool active = (&tab == activeTab());
    if (!e.internal.isEmpty()) {
        tab.internal = e.internal;
        tab.errorCrashed = false;
        if (e.internal == QLatin1String("newtab"))
            tab.url = QString();
        else if (e.internal == QLatin1String("error")
                 || e.internal == QLatin1String("view-source"))
            tab.url = e.url;
        else
            tab.url = tb::internalUrlForPage(e.internal);
        tab.title = e.title.isEmpty() ? pageTitle(e.internal) : e.title;
        tab.loading = false;
        if (e.internal == QLatin1String("settings")) {
            refreshDefaultBrowser();
            ensureWebView2Env();
        } else if (e.internal == QLatin1String("diagnostics")) {
            ensureWebView2Env();
        }
    } else {
        // Back to the WebView2 page that was underneath the internal page.
        // The engine stayed on that page the whole time; just unhide it.
        tab.internal.clear();
        tab.errorCrashed = false;
        tab.url = e.url;
        tab.title = e.title.isEmpty() ? titleForUrl(e.url) : e.title;
        tab.loading = false;
    }
    if (active)
        updateContentEdgeHover(false);
    updateVisibility();
    applyBounds();
    if (active) {
        emit activePageChanged();
        emit tabsChanged();
        emit urlChanged();
        emit titleChanged();
        emit loadingChanged();
        emit historyChanged();
        emit bookmarksChanged();
        emit errorChanged();
    }
    scheduleSessionSave();
}

void ShellController::syncWebHistoryEntry(Tab &tab)
{
    if (tab.history.isEmpty() || tab.historyIndex < 0
        || tab.historyIndex >= tab.history.size()
        || !tab.history.at(tab.historyIndex).internal.isEmpty()) {
        tab.history.clear();
        Tab::HistoryEntry e;
        e.url = tab.url;
        e.title = tab.title;
        tab.history.append(e);
        tab.historyIndex = 0;
        return;
    }
    if (tab.historyIndex + 1 < tab.history.size())
        tab.history.resize(tab.historyIndex + 1);
    tab.history[tab.historyIndex].url = tab.url;
    tab.history[tab.historyIndex].title = tab.title;
}

void ShellController::updateWebHistoryEntry(Tab &tab, const QString &url, const QString &title)
{
    for (int i = qMin(tab.historyIndex, int(tab.history.size()) - 1); i >= 0; --i) {
        Tab::HistoryEntry &e = tab.history[i];
        if (!e.internal.isEmpty())
            continue;
        if (!url.isEmpty())
            e.url = url;
        if (!title.isEmpty())
            e.title = title;
        else if (!e.url.isEmpty() && e.title.isEmpty())
            e.title = titleForUrl(e.url);
        return;
    }
}

void ShellController::openInternal(const QString &page)
{
    const QString p = page.toLower();
    if (!isOpenableInternalPage(p))
        return;
    if (m_findVisible) {
        if (WebView2Engine *e = activeEngine())
            e->stopFind();
        m_findVisible = false;
        m_findQuery.clear();
        m_findMatchCount = 0;
        emit findChanged();
    }
    Tab *t = activeTab();
    if (!t)
        return;
    updateContentEdgeHover(false);
    if (t->internal != p)
        pushInternalHistory(*t, p);
    applyInternalPageState(*t, p);
    updateVisibility();
    emit activePageChanged();
    emit tabsChanged();
    emit urlChanged();
    emit titleChanged();
    emit loadingChanged();
    emit historyChanged();
    emit bookmarksChanged();
}

void ShellController::goBack()
{
    Tab *t = activeTab();
    if (!t)
        return;
    if (!t->internal.isEmpty()) {
        if (isOpenableInternalPage(t->internal) && t->historyIndex > 0) {
            --t->historyIndex;
            restoreHistoryEntry(*t);
        }
        return;
    }
    if (t->engine)
        t->engine->back();
}

void ShellController::goForward()
{
    Tab *t = activeTab();
    if (!t)
        return;
    if (!t->internal.isEmpty()) {
        if (isOpenableInternalPage(t->internal)
            && t->historyIndex + 1 < t->history.size()) {
            ++t->historyIndex;
            restoreHistoryEntry(*t);
        }
        return;
    }
    if (t->historyIndex + 1 < t->history.size()) {
        ++t->historyIndex;
        restoreHistoryEntry(*t);
        return;
    }
    if (t->engine)
        t->engine->forward();
}

void ShellController::reload()
{
    Tab *t = activeTab();
    if (t && t->internal.isEmpty() && t->engine)
        t->engine->reload(false);
}

void ShellController::reloadIgnoringCache()
{
    Tab *t = activeTab();
    if (t && t->internal.isEmpty() && t->engine)
        t->engine->reload(true);
}

void ShellController::stopLoading()
{
    Tab *t = activeTab();
    if (t && t->internal.isEmpty() && t->engine)
        t->engine->stop();
}

void ShellController::printPage()
{
    Tab *t = activeTab();
    if (t && t->internal.isEmpty() && t->engine)
        t->engine->print();
}

void ShellController::viewSource()
{
    Tab *t = activeTab();
    if (!t || !t->internal.isEmpty() || !t->engine)
        return;
    const int tabId = t->id;
    const QString sourceUrl = t->url;
    t->engine->fetchSource([this, tabId, sourceUrl](const QString &source, bool ok) {
        Tab *tab = tabById(tabId);
        if (!tab)
            return;
        if (!ok) {
            showStatus(QStringLiteral("无法获取网页源代码"));
            return;
        }
        QString text = source;
        const qsizetype limit = 2 * 1024 * 1024;
        if (text.size() > limit) {
            text.truncate(limit);
            text += QStringLiteral("\n\n… 源码超过 2 MB，已截断");
        }
        tab->sourceText = text;
        tab->sourceUrl = sourceUrl;
        tab->internal = QStringLiteral("view-source");
        tab->title = QStringLiteral("网页源代码");
        tab->loading = false;
        m_viewSourceText = text;
        m_viewSourceUrl = sourceUrl;
        if (m_findVisible) {
            if (WebView2Engine *e = activeEngine())
                e->stopFind();
            m_findVisible = false;
            m_findQuery.clear();
            m_findMatchCount = 0;
            emit findChanged();
        }
        updateVisibility();
        emit activePageChanged();
        emit tabsChanged();
        emit urlChanged();
        emit titleChanged();
        emit viewSourceChanged();
    });
}

QString ShellController::viewSourceText() const
{
    const Tab *t = activeTab();
    if (t && t->internal == QLatin1String("view-source"))
        return t->sourceText;
    return m_viewSourceText;
}

QString ShellController::viewSourceUrl() const
{
    const Tab *t = activeTab();
    if (t && t->internal == QLatin1String("view-source"))
        return t->sourceUrl;
    return m_viewSourceUrl;
}

void ShellController::copySourceText()
{
    const Tab *t = activeTab();
    const QString text = t && t->internal == QLatin1String("view-source") ? t->sourceText
                                                                          : m_viewSourceText;
    if (QClipboard *cb = QGuiApplication::clipboard()) {
        cb->setText(text);
        showStatus(QStringLiteral("已复制源代码"));
    }
}

// ---------------------------------------------------------------------------
// Find
// ---------------------------------------------------------------------------

void ShellController::openFind()
{
    Tab *t = activeTab();
    if (!t || !t->internal.isEmpty())
        return;
    m_findVisible = true;
    emit findChanged();
    emit focusFindRequested();
    if (!m_findQuery.isEmpty() && activeEngine())
        activeEngine()->findText(m_findQuery, true, m_findMatchCase);
}

void ShellController::closeFind()
{
    if (!m_findVisible)
        return;
    if (WebView2Engine *e = activeEngine())
        e->stopFind();
    m_findVisible = false;
    m_findQuery.clear();
    m_findMatchCount = 0;
    m_findActiveIndex = 0;
    emit findChanged();
    if (WebView2Engine *e = activeEngine())
        e->executeScript(QStringLiteral("window.focus()"), nullptr);
}

void ShellController::setFindQuery(const QString &text)
{
    if (m_findQuery == text)
        return;
    m_findQuery = text;
    if (m_findQuery.isEmpty()) {
        if (WebView2Engine *e = activeEngine())
            e->stopFind();
        m_findMatchCount = 0;
        m_findActiveIndex = 0;
    } else if (WebView2Engine *e = activeEngine()) {
        e->findText(m_findQuery, true, m_findMatchCase);
    }
    emit findChanged();
}

void ShellController::setFindMatchCase(bool on)
{
    if (m_findMatchCase == on)
        return;
    m_findMatchCase = on;
    emit findChanged();
    if (!m_findQuery.isEmpty() && activeEngine())
        activeEngine()->findText(m_findQuery, true, m_findMatchCase);
}

void ShellController::findNext()
{
    if (m_findQuery.isEmpty())
        return;
    if (WebView2Engine *e = activeEngine())
        e->findText(m_findQuery, true, m_findMatchCase);
}

void ShellController::findPrev()
{
    if (m_findQuery.isEmpty())
        return;
    if (WebView2Engine *e = activeEngine())
        e->findText(m_findQuery, false, m_findMatchCase);
}

// ---------------------------------------------------------------------------
// Error page / process failure
// ---------------------------------------------------------------------------

QString ShellController::errorTitle() const
{
    const Tab *t = activeTab();
    return t ? t->errorTitle : QString();
}

QString ShellController::errorDetail() const
{
    const Tab *t = activeTab();
    return t ? t->errorDetail : QString();
}

int ShellController::errorCode() const
{
    const Tab *t = activeTab();
    return t ? t->errorCode : 0;
}

QString ShellController::errorUrl() const
{
    const Tab *t = activeTab();
    return t ? t->errorUrl : QString();
}

bool ShellController::errorIsProxy() const
{
    const Tab *t = activeTab();
    return t ? t->errorProxy : false;
}

bool ShellController::errorCrashed() const
{
    const Tab *t = activeTab();
    return t ? t->errorCrashed : false;
}

bool ShellController::hasProxyConfigured() const
{
    if (m_activeProxy.mode == QLatin1String("custom"))
        return true;
    for (const QString &arg : m_options.browserArguments) {
        if (arg.startsWith(QLatin1String("--proxy-server=")))
            return true;
    }
    return false;
}

void ShellController::setErrorForTab(Tab &tab, int status)
{
    const tb::ErrorInfo info = tb::errorInfoForStatus(status);
    tab.errorTitle = info.title;
    tab.errorDetail = info.detail;
    tab.errorCode = status;
    tab.errorUrl = tab.url;
    tab.errorCrashed = false;
    tab.errorProxy = info.proxyHint && hasProxyConfigured();
    tab.loading = false;
    tab.internal = QStringLiteral("error");
    tab.title = info.title;
    emit tabsChanged();
    if (&tab == activeTab()) {
        updateVisibility();
        applyBounds();
        emit activePageChanged();
        emit titleChanged();
        emit urlChanged();
        emit loadingChanged();
        emit errorChanged();
    }
}

void ShellController::setCrashForTab(Tab &tab)
{
    tab.errorTitle = QStringLiteral("页面进程崩溃");
    tab.errorDetail = QStringLiteral("页面渲染进程异常退出，可重新加载恢复。");
    tab.errorCode = -1;
    tab.errorUrl = tab.url;
    tab.errorCrashed = true;
    tab.errorProxy = false;
    tab.loading = false;
    tab.internal = QStringLiteral("error");
    tab.title = tab.errorTitle;
    emit tabsChanged();
    if (&tab == activeTab()) {
        updateVisibility();
        applyBounds();
        emit activePageChanged();
        emit titleChanged();
        emit urlChanged();
        emit loadingChanged();
        emit errorChanged();
    }
}

void ShellController::retryError()
{
    Tab *t = activeTab();
    if (!t || t->internal != QLatin1String("error"))
        return;
    const QString url = t->errorUrl.isEmpty() ? t->url : t->errorUrl;
    if (url.isEmpty())
        return;
    openUrl(url);
}

void ShellController::errorGoBack()
{
    Tab *t = activeTab();
    if (!t || t->internal != QLatin1String("error"))
        return;
    if (t->canGoBack && t->engine) {
        t->internal.clear();
        t->errorCrashed = false;
        t->loading = true;
        updateVisibility();
        applyBounds();
        t->engine->back();
        emit activePageChanged();
        emit tabsChanged();
        emit titleChanged();
        emit loadingChanged();
        emit errorChanged();
        return;
    }
    openInternal(QStringLiteral("newtab"));
}

void ShellController::openInEdge(const QString &url)
{
    QString target = url;
    if (target.isEmpty()) {
        const Tab *t = activeTab();
        if (!t)
            return;
        if (t->internal == QLatin1String("error") && !t->errorUrl.isEmpty())
            target = t->errorUrl;
        else
            target = t->url;
    }
    if (target.startsWith(QLatin1String("breezer://"))
        || target.startsWith(QLatin1String("tenderbrowser://")))
        return;
    openWithEdge(target);
}

// ---------------------------------------------------------------------------
// Permissions / external protocols
// ---------------------------------------------------------------------------

void ShellController::processNextPermission()
{
    if (m_permissionVisible)
        return;
    while (!m_permQueue.isEmpty()) {
        const PendingPermission p = m_permQueue.takeFirst();
        if (!p.engine) {
            // The engine was closed while the request was queued.
            continue;
        }
        m_currentPermission = p;
        m_permissionOrigin = p.origin;
        m_permissionKindName = tb::permissionKindName(p.kind);
        m_permissionDescription = tb::permissionDescription(p.kind);
        m_permissionVisible = true;
        emit permissionChanged();
        return;
    }
}

void ShellController::respondPermission(int decision)
{
    if (!m_permissionVisible)
        return;
    const PendingPermission p = m_currentPermission;
    const bool allow = decision != 0;
    if (decision == 2 && m_store) {
        m_store->setPermissionDecision(p.origin, p.kind, 1);
        emit permissionsChanged();
    }
    if (p.engine)
        p.engine->resolvePermission(p.requestId, allow);
    m_permissionVisible = false;
    m_currentPermission = PendingPermission();
    emit permissionChanged();
    processNextPermission();
}

void ShellController::processNextExternal()
{
    if (m_externalDialogVisible)
        return;
    while (!m_externalQueue.isEmpty()) {
        const PendingExternal e = m_externalQueue.takeFirst();
        if (!tb::isSafeExternalUrl(e.url))
            continue;
        m_externalUrl = e.url;
        m_externalScheme = e.scheme;
        m_externalSchemeName = tb::externalSchemeName(e.scheme);
        m_externalDialogVisible = true;
        emit externalDialogChanged();
        return;
    }
}

void ShellController::respondExternal(bool allow, bool remember)
{
    if (!m_externalDialogVisible)
        return;
    const QString url = m_externalUrl;
    const QString scheme = m_externalScheme;
    m_externalDialogVisible = false;
    emit externalDialogChanged();
    if (remember && m_settings && !scheme.isEmpty())
        saveSetting(QStringLiteral("protocol.") + scheme, allow ? QStringLiteral("allow")
                                                                : QStringLiteral("deny"));
    if (allow && tb::isSafeExternalUrl(url))
        shellOpenExternal(url);
    processNextExternal();
}

void ShellController::showStatus(const QString &message)
{
    m_statusText = message;
    emit statusChanged();
    const QString captured = message;
    QTimer::singleShot(2600, this, [this, captured]() {
        if (m_statusText == captured) {
            m_statusText.clear();
            emit statusChanged();
        }
    });
}

void ShellController::showDownloadToast(const QString &title, const QString &subtitle,
                                        bool failed, const QString &path)
{
    m_toastQueue.append(ToastItem{title, subtitle, failed, path});
    if (!m_toastVisible)
        showNextToast();
    else
        emit toastChanged();
}

void ShellController::showNextToast()
{
    if (m_toastQueue.isEmpty()) {
        m_toastVisible = false;
        m_toastHovered = false;
        m_toastRemainingMs = 0;
        emit toastChanged();
        return;
    }
    const ToastItem item = m_toastQueue.takeFirst();
    m_toastVisible = true;
    m_toastTitle = item.title;
    m_toastSubtitle = item.subtitle;
    m_toastFailed = item.failed;
    m_toastActionPath = item.path;
    m_toastActionText = item.failed ? QStringLiteral("查看") : QStringLiteral("打开所在文件夹");
    m_toastHovered = false;
    m_toastRemainingMs = 4000;
    emit toastChanged();
    if (m_toastTimer)
        m_toastTimer->start(4000);
}

void ShellController::dismissToast()
{
    if (!m_toastVisible && m_toastQueue.isEmpty())
        return;
    if (m_toastTimer)
        m_toastTimer->stop();
    m_toastVisible = false;
    m_toastHovered = false;
    m_toastRemainingMs = 0;
    emit toastChanged();
    if (!m_toastQueue.isEmpty())
        showNextToast();
}

void ShellController::setToastHover(bool hovered)
{
    if (m_toastHovered == hovered || !m_toastVisible || !m_toastTimer)
        return;
    m_toastHovered = hovered;
    if (hovered) {
        if (m_toastTimer->isActive()) {
            m_toastRemainingMs = qMax(600, m_toastTimer->remainingTime());
            m_toastTimer->stop();
        }
    } else if (!m_toastTimer->isActive()) {
        m_toastTimer->start(qMax(600, m_toastRemainingMs));
    }
}

void ShellController::toastAction()
{
    const bool failed = m_toastFailed;
    const QString path = m_toastActionPath;
    dismissToast();
    if (failed)
        openInternal(QStringLiteral("downloads"));
    else
        openDownloadFolder(path);
}

void ShellController::toastOpenDownloads()
{
    dismissToast();
    openInternal(QStringLiteral("downloads"));
}

// ---------------------------------------------------------------------------
// Permissions / browsing data / diagnostics (M5)
// ---------------------------------------------------------------------------

QVariantList ShellController::permissions() const
{
    QVariantList out;
    if (!m_store)
        return out;
    for (const PermissionEntry &p : m_store->permissions()) {
        QVariantMap m;
        m.insert(QStringLiteral("origin"), p.origin);
        m.insert(QStringLiteral("kind"), p.kind);
        m.insert(QStringLiteral("kindName"), tb::permissionKindName(p.kind));
        m.insert(QStringLiteral("decision"), p.decision);
        m.insert(QStringLiteral("decisionName"),
                 p.decision == 1 ? QStringLiteral("允许") : QStringLiteral("阻止"));
        m.insert(QStringLiteral("updatedAt"), p.updatedAt);
        out.append(m);
    }
    return out;
}

void ShellController::setPermissionDecision(const QString &origin, int kind, int decision)
{
    if (!m_store || origin.isEmpty() || (decision != 0 && decision != 1 && decision != 2))
        return;
    m_store->setPermissionDecision(origin, kind, decision);
    emit permissionsChanged();
}

void ShellController::clearBrowsingData(bool history, bool cache, bool cookies, bool downloads)
{
    if (history && m_store) {
        m_store->clearHistory();
        m_store->clearSearchHistory();
        emit historyStoreChanged();
    }
    if ((history || cookies) && m_store) {
        m_store->clearFavicons();
        m_favicons.clear();
        m_faviconUpgradeTried.clear();
        if (m_faviconFetcher)
            m_faviconFetcher->cancelAll();
        emit historyStoreChanged();
        emit bookmarksChanged();
    }
    if (downloads)
        clearFinishedDownloads();
    quint32 flags = 0;
    if (history)
        flags |= tb::ClearBrowsingHistory;
    if (cache)
        flags |= tb::ClearBrowsingCache;
    if (cookies)
        flags |= tb::ClearBrowsingCookies;
    if (flags != 0)
        ensureWebView2Env();
    if (flags != 0 && m_env) {
        m_env->clearBrowsingData(flags, [this](bool ok, const QString &error) {
            showStatus(ok ? QStringLiteral("已清除浏览数据")
                          : (QStringLiteral("清除失败：") + error));
        });
    } else {
        showStatus(QStringLiteral("已清除浏览数据"));
    }
}

QVariantMap ShellController::diagnostics() const
{
    QVariantMap m;
    m.insert(QStringLiteral("appVersion"), appVersion());
    m.insert(QStringLiteral("webView2Version"), webView2Version());
    m.insert(QStringLiteral("qtVersion"), qtVersion());
    m.insert(QStringLiteral("configDir"), configDir());
    m.insert(QStringLiteral("running"), m_diagRunning);
    m.insert(QStringLiteral("ran"), !m_diagResult.isEmpty());
    m.insert(QStringLiteral("timestamp"), m_diagTimestamp);
    m.insert(QStringLiteral("userAgent"), m_diagResult.value(QStringLiteral("ua")).toString());
    m.insert(QStringLiteral("results"), m_diagResult);
    return m;
}

void ShellController::runDiagnostics()
{
    if (m_diagRunning)
        return;
    WebView2Engine *engine = activeEngine();
    if (!engine) {
        for (Tab &t : m_tabs) {
            if (t.engine) {
                engine = t.engine;
                break;
            }
        }
    }
    if (!engine)
        ensureWebView2Env();
    if (!engine && m_env && m_window) {
        if (!m_diagEngine) {
            m_diagEngine = new WebView2Engine(m_env, this);
            m_diagEngine->setVisible(false);
            m_diagEngine->initialize(reinterpret_cast<void *>(m_window->winId()));
        }
        engine = m_diagEngine;
    }
    if (!engine) {
        showStatus(QStringLiteral("诊断不可用：引擎未就绪"));
        return;
    }
    m_diagRunning = true;
    emit diagnosticsChanged();
    if (!engine->isReady()) {
        connect(engine, &BrowserEngine::ready, this, [this]() {
            m_diagRunning = false;
            runDiagnostics();
        }, Qt::SingleShotConnection);
        return;
    }
    engine->executeScript(tb::compatProbeScript(), [this](const QString &raw, bool ok) {
        m_diagRunning = false;
        if (ok) {
            const QJsonValue value = tb::decodeExecuteScriptResult(raw);
            m_diagResult = value.toObject().toVariantMap();
        }
        m_diagTimestamp = QDateTime::currentDateTime().toString(Qt::ISODate);
        emit diagnosticsChanged();
    });
}

void ShellController::copyDiagnosticsReport()
{
    const QVariantMap d = diagnostics();
    QStringList lines;
    lines << QStringLiteral("Breezer 诊断报告");
    lines << QStringLiteral("时间: %1").arg(d.value(QStringLiteral("timestamp")).toString());
    lines << QStringLiteral("版本: %1").arg(d.value(QStringLiteral("appVersion")).toString());
    lines << QStringLiteral("WebView2 Runtime: %1").arg(d.value(QStringLiteral("webView2Version")).toString());
    lines << QStringLiteral("Qt: %1").arg(d.value(QStringLiteral("qtVersion")).toString());
    lines << QStringLiteral("配置目录: %1").arg(d.value(QStringLiteral("configDir")).toString());
    lines << QStringLiteral("UA: %1").arg(d.value(QStringLiteral("userAgent")).toString());
    lines << QStringLiteral("能力:");
    const QVariantMap results = d.value(QStringLiteral("results")).toMap();
    QStringList keys = results.keys();
    keys.sort();
    for (const QString &key : keys)
        lines << QStringLiteral("  %1 = %2").arg(key, results.value(key).toString());
    if (QClipboard *cb = QGuiApplication::clipboard()) {
        cb->setText(lines.join(QLatin1Char('\n')));
        showStatus(QStringLiteral("已复制诊断报告"));
    }
}

// ---------------------------------------------------------------------------
// Context menu actions
// ---------------------------------------------------------------------------

void ShellController::contextOpenLinkNewTab()
{
    const QString url = m_contextMenuInfo.value(QStringLiteral("linkUri")).toString();
    closeContextMenu();
    if (!url.isEmpty())
        newTab(url);
}

void ShellController::contextOpenLinkNewWindow()
{
    const QString url = m_contextMenuInfo.value(QStringLiteral("linkUri")).toString();
    closeContextMenu();
    if (!url.isEmpty())
        newWindow(url);
}

void ShellController::contextCopyLink()
{
    const QString url = m_contextMenuInfo.value(QStringLiteral("linkUri")).toString();
    closeContextMenu();
    if (!url.isEmpty() && QGuiApplication::clipboard())
        QGuiApplication::clipboard()->setText(url);
}

void ShellController::contextCopyLinkText()
{
    const QString text = m_contextMenuInfo.value(QStringLiteral("linkText")).toString();
    closeContextMenu();
    if (!text.isEmpty() && QGuiApplication::clipboard())
        QGuiApplication::clipboard()->setText(text);
}

void ShellController::contextOpenImageNewTab()
{
    const QString url = m_contextMenuInfo.value(QStringLiteral("imageUri")).toString();
    closeContextMenu();
    if (!url.isEmpty())
        newTab(url);
}

void ShellController::contextCopyImageUrl()
{
    const QString url = m_contextMenuInfo.value(QStringLiteral("imageUri")).toString();
    closeContextMenu();
    if (!url.isEmpty() && QGuiApplication::clipboard())
        QGuiApplication::clipboard()->setText(url);
}

void ShellController::contextEdit(const QString &command)
{
    closeContextMenu();
    if (WebView2Engine *e = activeEngine())
        e->editingCommand(command);
}

void ShellController::contextPrint()
{
    closeContextMenu();
    printPage();
}

void ShellController::contextViewSource()
{
    closeContextMenu();
    viewSource();
}

void ShellController::contextOpenInEdge()
{
    const QString pageUri = m_contextMenuInfo.value(QStringLiteral("pageUri")).toString();
    closeContextMenu();
    openInEdge(pageUri);
}

void ShellController::contextSearchSelection()
{
    const QString text = m_contextMenuInfo.value(QStringLiteral("selectedText")).toString().trimmed();
    closeContextMenu();
    if (text.isEmpty())
        return;
    openUrl(tb::searchUrl(text, m_searchEngine));
}

void ShellController::contextOpenSelectedUrl()
{
    const QString url = m_contextMenuInfo.value(QStringLiteral("selectedUrl")).toString();
    closeContextMenu();
    if (!url.isEmpty())
        openUrl(url);
}

void ShellController::contextFillPassword()
{
    closeContextMenu();
    Tab *t = activeTab();
    if (!t || t->internal != QString() || t->url.isEmpty())
        return;
    const QString host = QUrl(t->url).host().toLower();
    if (!m_store || host.isEmpty())
        return;
    const QList<PasswordEntry> entries = m_store->passwordsForHost(host);
    if (entries.isEmpty()) {
        showStatus(QStringLiteral("没有保存此网站的密码"));
        return;
    }
    const QString pass = decryptSecret(entries.first().encryptedPassword);
    if (pass.isEmpty()) {
        showStatus(QStringLiteral("密码解密失败"));
        return;
    }
    if (t->engine)
        t->engine->executeScript(passwordFillScript(entries.first().username, pass), nullptr);
    showStatus(QStringLiteral("已填充保存的密码"));
}

void ShellController::contextBack()
{
    closeContextMenu();
    goBack();
}

// ---------------------------------------------------------------------------
// Link drag & drop onto the tab strip + image "另存到…" save dialog
// ---------------------------------------------------------------------------

void ShellController::setLinkDropHover(bool on)
{
    if (m_linkDropHover == on)
        return;
    m_linkDropHover = on;
    emit linkDropHoverChanged();
}

bool ShellController::acceptLinkDropAt(int screenX, int screenY) const
{
    if (!m_window || !m_window->isVisible() || m_fullScreen)
        return false;
    const HWND hwnd = reinterpret_cast<HWND>(m_window->winId());
    if (!hwnd)
        return false;
    RECT wr{};
    if (!GetWindowRect(hwnd, &wr))
        return false;
    const qreal dpr = m_window->devicePixelRatio();
    if (dpr <= 0)
        return false;
    const qreal logicalX = (screenX - wr.left) / dpr;
    const qreal logicalY = (screenY - wr.top) / dpr;
    // Tab strip is the top 40 logical px of the chrome (BrowserWindow.qml).
    return logicalX >= 0 && logicalX <= m_window->width()
        && logicalY >= 0 && logicalY <= 42;
}

void ShellController::dropLinks(const QStringList &urls, int screenX, int screenY)
{
    if (!acceptLinkDropAt(screenX, screenY))
        return;
    int opened = 0;
    for (const QString &raw : urls) {
        const QUrl u(raw.trimmed());
        if (!u.isValid() || (u.scheme() != QLatin1String("http")
                             && u.scheme() != QLatin1String("https")))
            continue;
        newTab(u.toString());
        ++opened;
    }
    if (opened > 0)
        showStatus(opened == 1 ? QStringLiteral("已在新标签页打开链接")
                               : QStringLiteral("已在新标签页打开 %1 个链接").arg(opened));
}

void ShellController::openPicker(const QString &mode, const QString &title,
                                 const QString &filter, const QString &initialDir,
                                 const QString &initialName, const QString &initialExt,
                                 const QString &purpose, const QString &url, bool multi)
{
    if (m_pickerPending) {
        const QString previousPurpose = m_pickerPurpose;
        m_pickerPending = false;
        if (m_tenderPicker)
            m_tenderPicker->cancel();
        if (previousPurpose == QLatin1String("webFile")) {
            cancelPendingWebFile();
            QTimer::singleShot(0, this, [this]() { processNextWebFileRequest(); });
        }
    }
    m_saveDialogMode = mode;
    m_saveDialogTitle = title;
    m_saveDialogFilter = filter;
    m_pickerPurpose = purpose;
    m_pickerMulti = multi && mode == QLatin1String("open");
    m_saveDialogUrl = url;
    m_saveDialogName = initialName;
    m_saveDialogExt = initialExt;
    // Resolve the starting directory: explicit existing dir/file parent, then
    // the last-used save dir, then Pictures / Downloads / home.
    QString dir;
    if (!initialDir.isEmpty()) {
        const QFileInfo fi(initialDir);
        if (fi.isDir() && fi.exists())
            dir = fi.absoluteFilePath();
        else if (fi.exists())
            dir = fi.absolutePath();
        else if (QDir(fi.absolutePath()).exists())
            dir = fi.absolutePath();
    }
    if (dir.isEmpty() && m_settings)
        dir = m_settings->value(QStringLiteral("browser.lastSaveDir")).toString();
    if (dir.isEmpty() || !QDir(dir).exists())
        dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (dir.isEmpty() || !QDir(dir).exists())
        dir = m_downloadDir;
    if (dir.isEmpty() || !QDir(dir).exists())
        dir = QDir::homePath();
    m_saveDialogDir = QDir::cleanPath(dir);

    // Prefer Tender's picker over IPC; fall back to the local SaveFileDialog
    // only when Tender is unavailable, busy, locked, or the protocol errors.
    TenderPickerClient::Request req;
    req.mode = m_saveDialogMode;
    req.title = m_saveDialogTitle;
    req.startDir = m_saveDialogDir;
    req.requester = QStringLiteral("breezer");
    req.multi = m_pickerMulti;
    if (m_saveDialogMode == QLatin1String("save")) {
        QString ext = m_saveDialogExt.trimmed().toLower();
        while (ext.startsWith(QLatin1Char('.')))
            ext.remove(0, 1);
        req.defaultExt = ext;
        req.filter = ext.isEmpty() ? m_saveDialogFilter
                                   : QStringLiteral("*.") + ext;
        QString name = m_saveDialogName.trimmed();
        if (!ext.isEmpty() && !name.endsWith(QLatin1Char('.') + ext, Qt::CaseInsensitive))
            name += QLatin1Char('.') + ext;
        req.suggestedName = name;
    } else {
        req.filter = m_saveDialogFilter;
    }
    if (QWindow *w = mainWindow()) {
        req.ownerHwnd = quintptr(w->winId());
        req.ownerRect = w->geometry();
    }
    m_pickerPending = true;
    m_saveDialogVisible = false;
    emit saveDialogChanged();
    if (m_tenderPicker)
        m_tenderPicker->pick(req);
    else
        showFallbackSaveDialog();
}

void ShellController::showFallbackSaveDialog()
{
    m_pickerPending = false;
    if (m_saveDialogVisible)
        return;
    if (m_pickerPurpose == QLatin1String("webFile") && m_pickerMulti)
        showStatus(QStringLiteral("Tender 选择器不可用，本地选择器仅支持单选"));
    m_saveDialogVisible = true;
    emit saveDialogChanged();
}

void ShellController::onTenderPickerFinished(const QString &result, const QStringList &paths,
                                             const QString &error)
{
    Q_UNUSED(error);
    if (!m_pickerPending)
        return;
    const QString mode = m_saveDialogMode;
    const QString purpose = m_pickerPurpose;
    if (result == QLatin1String("cancelled")) {
        m_pickerPending = false;
        m_saveDialogVisible = false;
        m_pickerPurpose.clear();
        m_saveDialogUrl.clear();
        m_pickerMulti = false;
        emit saveDialogChanged();
        if (purpose == QLatin1String("webFile")) {
            cancelPendingWebFile();
            QTimer::singleShot(0, this, [this]() { processNextWebFileRequest(); });
        }
        return;
    }
    if (result == QLatin1String("ok") && !paths.isEmpty()) {
        m_pickerPending = false;
        if (mode == QLatin1String("save")) {
            m_pickerMulti = false;
            const QFileInfo fi(paths.first());
            const QString full = fi.fileName();
            const int dot = full.lastIndexOf(QLatin1Char('.'));
            const QString base = dot > 0 ? full.left(dot) : full;
            const QString ext = dot > 0 ? full.mid(dot + 1) : QString();
            saveDialogConfirm(fi.absolutePath(), base, ext);
            m_pickerPurpose.clear();
            return;
        }
        if (purpose == QLatin1String("webFile")) {
            m_saveDialogVisible = false;
            m_pickerMulti = false;
            m_pickerPurpose.clear();
            emit saveDialogChanged();
            deliverWebFiles(paths);
            QTimer::singleShot(0, this, [this]() { processNextWebFileRequest(); });
            return;
        }
        acceptPickerPath(paths.value(0));
        return;
    }
    // error / busy / locked / unavailable: keep Breezer usable with the
    // temporary local dialog (webFile requests degrade to single-select).
    showFallbackSaveDialog();
}

void ShellController::onFileInputRequested(int tabId, WebView2Engine *engine,
                                           const QString &inputId, bool multiple,
                                           const QString &accept)
{
    Tab *t = tabById(tabId);
    if (!t || t != activeTab() || !engine || inputId.isEmpty())
        return;
    if (m_webFileQueue.size() >= 8) {
        engine->cancelFileInput(inputId);
        showStatus(QStringLiteral("文件选择请求过多"));
        return;
    }
    PendingWebFileRequest req;
    req.engine = engine;
    req.inputId = inputId;
    req.multiple = multiple;
    req.accept = accept.left(500);
    m_webFileQueue.append(req);
    processNextWebFileRequest();
}

void ShellController::processNextWebFileRequest()
{
    while (!m_webFileQueue.isEmpty()) {
        if (m_pickerPending || m_saveDialogVisible)
            return;
        PendingWebFileRequest req = m_webFileQueue.takeFirst();
        if (!req.engine)
            continue;
        m_pendingWebFile = req;
        const QString filter = tb::acceptToFilter(req.accept);
        const QString title = req.multiple ? QStringLiteral("选择文件（可多选）")
                                           : QStringLiteral("选择文件");
        openPicker(QStringLiteral("open"), title, filter, QString(), QString(), QString(),
                   QStringLiteral("webFile"), QString(), req.multiple);
        return;
    }
}

void ShellController::cancelPendingWebFile()
{
    if (m_pendingWebFile.engine && !m_pendingWebFile.inputId.isEmpty())
        m_pendingWebFile.engine->cancelFileInput(m_pendingWebFile.inputId);
    m_pendingWebFile = PendingWebFileRequest();
}

void ShellController::deliverWebFiles(const QStringList &paths)
{
    const PendingWebFileRequest req = m_pendingWebFile;
    m_pendingWebFile = PendingWebFileRequest();
    if (!req.engine || req.inputId.isEmpty())
        return;
    QStringList selected = paths;
    if (!req.multiple && selected.size() > 1)
        selected = selected.mid(0, 1);
    if (selected.isEmpty()) {
        req.engine->cancelFileInput(req.inputId);
        return;
    }
    constexpr int kMaxFiles = 20;
    constexpr qint64 kMaxFileBytes = 64LL * 1024 * 1024;
    constexpr qint64 kMaxTotalBytes = 128LL * 1024 * 1024;
    auto fail = [&req, this](const QString &message) {
        showStatus(message);
        req.engine->cancelFileInput(req.inputId);
    };
    if (selected.size() > kMaxFiles) {
        fail(QStringLiteral("文件数量超过上限（最多 20 个），已取消上传"));
        return;
    }
    QJsonArray files;
    qint64 total = 0;
    for (const QString &raw : selected) {
        const QFileInfo fi(raw);
        if (!fi.exists() || !fi.isFile()) {
            fail(QStringLiteral("所选文件不可用，已取消上传"));
            return;
        }
        if (fi.size() > kMaxFileBytes || total + fi.size() > kMaxTotalBytes) {
            fail(QStringLiteral("文件过大，已取消上传"));
            return;
        }
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly)) {
            fail(QStringLiteral("无法读取所选文件，已取消上传"));
            return;
        }
        const QByteArray data = f.readAll();
        f.close();
        total += data.size();
        if (total > kMaxTotalBytes) {
            fail(QStringLiteral("文件过大，已取消上传"));
            return;
        }
        QJsonObject entry;
        entry.insert(QStringLiteral("name"), fi.fileName());
        entry.insert(QStringLiteral("mime"), tb::mimeForFileName(fi.fileName()));
        entry.insert(QStringLiteral("b64"), QString::fromLatin1(data.toBase64()));
        files.append(entry);
    }
    req.engine->deliverFiles(req.inputId, files);
}

void ShellController::openImageSaveDialog()
{
    QString pageUri = m_contextMenuInfo.value(QStringLiteral("pageUri")).toString();
    QString imageUri = m_contextMenuInfo.value(QStringLiteral("imageUri")).toString();
    QString linkUri = m_contextMenuInfo.value(QStringLiteral("linkUri")).toString();
    closeContextMenu();
    QString target = !imageUri.isEmpty() ? imageUri : linkUri;
    if (target.isEmpty())
        return;
    // Resolve relative URLs against the page URI.
    if (pageUri.isEmpty()) {
        Tab *t = activeTab();
        if (t)
            pageUri = t->url;
    }
    if (!pageUri.isEmpty())
        target = QUrl(pageUri).resolved(QUrl(target)).toString();
    const QUrl u(target);
    const bool httpScheme = u.isValid()
        && (u.scheme() == QLatin1String("http") || u.scheme() == QLatin1String("https"));
    if (!httpScheme) {
        // data:/blob: 图片不在 http 下载通道里，沿用页内 anchor 下载
        // （交给 WebView2 原生下载拦截写入默认下载目录）。
        WebView2Engine *e = activeEngine();
        if (e && u.isValid()
            && (u.scheme() == QLatin1String("data") || u.scheme() == QLatin1String("blob"))) {
            const QString escapedUrl =
                QJsonDocument(QJsonArray{target}).toJson(QJsonDocument::Compact);
            const QString quoted = escapedUrl.mid(1, escapedUrl.size() - 2);
            e->executeScript(
                QStringLiteral("(function(){var a=document.createElement('a');a.href=%1;"
                               "a.download='';document.body.appendChild(a);a.click();"
                               "setTimeout(function(){a.remove();},0);return 'ok';})()")
                    .arg(quoted),
                nullptr);
            return;
        }
        showStatus(QStringLiteral("仅支持另存 http/https 图片链接"));
        return;
    }
    QString stem;
    QString ext;
    suggestedImageFile(target, &stem, &ext);
    openPicker(QStringLiteral("save"), QStringLiteral("另存到"), QString(),
               QString(), stem, ext, QStringLiteral("saveImage"), target);
}

void ShellController::closeSaveDialog()
{
    const bool hadPending = m_pickerPending;
    const QString purpose = m_pickerPurpose;
    m_pickerPending = false;
    m_pickerMulti = false;
    if (hadPending && m_tenderPicker)
        m_tenderPicker->cancel();
    if (!m_saveDialogVisible && !hadPending)
        return;
    m_saveDialogVisible = false;
    emit saveDialogChanged();
    if (purpose == QLatin1String("webFile")) {
        m_pickerPurpose.clear();
        cancelPendingWebFile();
        QTimer::singleShot(0, this, [this]() { processNextWebFileRequest(); });
    }
}

void ShellController::saveDialogSetDir(const QString &dir)
{
    const QString clean = QDir::cleanPath(dir.trimmed());
    if (clean.isEmpty() || !QDir(clean).exists())
        return;
    m_saveDialogDir = clean;
    emit saveDialogChanged();
}

void ShellController::saveDialogUp()
{
    QDir d(m_saveDialogDir);
    if (!d.cdUp())
        return;
    m_saveDialogDir = QDir::cleanPath(d.absolutePath());
    emit saveDialogChanged();
}

QVariantList ShellController::saveDialogEntries(const QString &dir) const
{
    QVariantList out;
    QDir d(dir.isEmpty() ? m_saveDialogDir : dir);
    if (!d.exists())
        return out;
    const QFileInfoList infos = d.entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot,
        QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
    // Mode-aware filtering: folder mode shows directories only; open mode
    // shows directories + files matching '*' ';'-separated wildcard patterns.
    QList<QRegularExpression> patterns;
    if (m_saveDialogMode == QLatin1String("open") && !m_saveDialogFilter.isEmpty()) {
        for (const QString &raw : m_saveDialogFilter.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
            const QString p = raw.trimmed();
            if (p.isEmpty())
                continue;
            patterns.append(QRegularExpression(
                QRegularExpression::wildcardToRegularExpression(p),
                QRegularExpression::CaseInsensitiveOption));
        }
    }
    int count = 0;
    for (const QFileInfo &fi : infos) {
        if (++count > 500)
            break;
        if (m_saveDialogMode == QLatin1String("folder") && !fi.isDir())
            continue;
        if (m_saveDialogMode == QLatin1String("open") && !fi.isDir()
            && !patterns.isEmpty()) {
            bool match = false;
            for (const QRegularExpression &re : patterns) {
                if (re.match(fi.fileName()).hasMatch()) {
                    match = true;
                    break;
                }
            }
            if (!match)
                continue;
        }
        QVariantMap m;
        m.insert(QStringLiteral("name"), fi.fileName());
        m.insert(QStringLiteral("path"), QDir::cleanPath(fi.absoluteFilePath()));
        m.insert(QStringLiteral("isDir"), fi.isDir());
        m.insert(QStringLiteral("isImage"), !fi.isDir()
                 && urlLooksLikeImage(QStringLiteral("file:///") + fi.absoluteFilePath()));
        m.insert(QStringLiteral("suffix"), fi.suffix().toLower());
        m.insert(QStringLiteral("size"), fi.isDir() ? qint64(0) : fi.size());
        m.insert(QStringLiteral("modified"),
                 fi.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm")));
        out.append(m);
    }
    return out;
}

QVariantList ShellController::saveDialogPlaces() const
{
    QVariantList out;
    auto addPlace = [&out](const QString &label, const QString &path, const QString &glyph) {
        if (path.isEmpty() || !QDir(path).exists())
            return;
        QVariantMap m;
        m.insert(QStringLiteral("label"), label);
        m.insert(QStringLiteral("path"), QDir::cleanPath(path));
        m.insert(QStringLiteral("glyph"), glyph);
        out.append(m);
    };
    addPlace(QStringLiteral("桌面"),
             QStandardPaths::writableLocation(QStandardPaths::DesktopLocation),
             QStringLiteral("\uE7F4"));
    addPlace(QStringLiteral("文档"),
             QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
             QStringLiteral("\uE8A5"));
    addPlace(QStringLiteral("下载"),
             QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
             QStringLiteral("\uE896"));
    addPlace(QStringLiteral("图片"),
             QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
             QStringLiteral("\uEB9F"));
    addPlace(QStringLiteral("主目录"), QDir::homePath(), QStringLiteral("\uE80F"));
    const QFileInfoList drives = QDir::drives();
    for (const QFileInfo &drive : drives) {
        addPlace(drive.absoluteFilePath(), drive.absoluteFilePath(), QStringLiteral("\uE8B7"));
    }
    return out;
}

void ShellController::saveDialogConfirm(const QString &dir, const QString &name,
                                        const QString &ext)
{
    if (m_saveDialogUrl.isEmpty())
        return;
    QString targetDir = QDir::cleanPath(dir.trimmed());
    if (targetDir.isEmpty() || !QDir(targetDir).exists()) {
        showStatus(QStringLiteral("保存位置不存在"));
        return;
    }
    QString base = sanitizeFilePart(name.trimmed());
    if (base.isEmpty())
        base = QStringLiteral("image");
    const QString suffix = sanitizeExtension(ext);
    if (!suffix.isEmpty() && !base.endsWith(QLatin1Char('.') + suffix, Qt::CaseInsensitive))
        base += QLatin1Char('.') + suffix;
    QString targetPath = QDir(targetDir).absoluteFilePath(base);
    if (QFileInfo::exists(targetPath)) {
        const qlonglong dot = base.lastIndexOf(QLatin1Char('.'));
        const QString stem = dot > 0 ? base.left(int(dot)) : base;
        const QString tail = dot > 0 ? base.mid(int(dot)) : QString();
        for (int i = 2; i < 1000; ++i) {
            targetPath = QDir(targetDir).absoluteFilePath(
                QStringLiteral("%1 (%2)%3").arg(stem).arg(i).arg(tail));
            if (!QFileInfo::exists(targetPath))
                break;
        }
    }
    const QString url = m_saveDialogUrl;
    m_saveDialogDir = targetDir;
    m_saveDialogVisible = false;
    m_pickerPending = false;
    saveSetting(QStringLiteral("browser.lastSaveDir"), targetDir);
    emit saveDialogChanged();

    // Show the download row immediately (progress events key off targetPath).
    const QString fileName = QFileInfo(targetPath).fileName();
    QVariantMap entry;
    entry.insert(QStringLiteral("key"), targetPath);
    entry.insert(QStringLiteral("name"), fileName);
    entry.insert(QStringLiteral("url"), url);
    entry.insert(QStringLiteral("path"), targetPath);
    entry.insert(QStringLiteral("engine"), QStringLiteral("segmented"));
    entry.insert(QStringLiteral("state"), QStringLiteral("active"));
    entry.insert(QStringLiteral("received"), qint64(0));
    entry.insert(QStringLiteral("total"), qint64(0));
    entry.insert(QStringLiteral("streams"), 0);
    entry.insert(QStringLiteral("speed"), qint64(0));
    entry.insert(QStringLiteral("error"), QString());
    entry.insert(QStringLiteral("startedAt"), QDateTime::currentMSecsSinceEpoch());
    if (updateDownloadEntry(targetPath, [&](QVariantMap &m) { m = entry; }) < 0)
        m_downloads.append(entry);
    persistDownloadEntry(entry, true);
    emit downloadsChanged();

    Tab *tab = activeTab();
    const QString referer = tab ? tab->url : QString();
    WebView2Engine *engine = activeEngine();
    const QString userAgent = engine ? engine->userAgent() : QString();
    auto enqueue = [this, url, targetPath, referer, userAgent](const QString &cookie) {
        if (!g_downloadManager) {
            showStatus(QStringLiteral("下载管理器不可用"));
            return;
        }
        tb::DownloadRequest req;
        req.key = targetPath;
        req.url = QUrl(url);
        req.targetPath = targetPath;
        req.cookieHeader = cookie;
        req.referer = referer;
        req.userAgent = userAgent;
        req.proxy = m_activeProxy.proxyForUrl(req.url);
        g_downloadManager->enqueue(req, m_downloadStreams);
    };
    if (engine) {
        QPointer<ShellController> self(this);
        engine->fetchCookieHeader(url, [self, enqueue](const QString &cookie) {
            if (!self)
                return;
            enqueue(cookie);
        });
    } else {
        enqueue(QString());
    }
    showStatus(QStringLiteral("开始另存到 ") + targetPath);
}

void ShellController::contextForward()
{
    closeContextMenu();
    goForward();
}

void ShellController::contextReload()
{
    closeContextMenu();
    reload();
}

// ---------------------------------------------------------------------------
// Zoom
// ---------------------------------------------------------------------------

int ShellController::zoomPercent() const
{
    const Tab *t = activeTab();
    return t ? qRound(t->zoom * 100.0) : 100;
}

void ShellController::applyZoomPercent(int percent)
{
    Tab *t = activeTab();
    if (!t || !t->internal.isEmpty())
        return;
    t->zoom = percent / 100.0;
    const QString host = QUrl(t->url).host().toLower();
    if (m_store && !host.isEmpty()) {
        m_store->setZoomForHost(host, t->zoom);
        t->zoomHost = host;
    }
    if (t->engine) {
        m_zoomApplyInProgress = true;
        t->engine->setZoom(t->zoom);
        m_zoomApplyInProgress = false;
    }
    emit zoomChanged();
}

void ShellController::zoomIn()
{
    const int cur = zoomPercent();
    for (int step : kZoomSteps) {
        if (step > cur) {
            applyZoomPercent(step);
            return;
        }
    }
}

void ShellController::zoomOut()
{
    const int cur = zoomPercent();
    for (int i = int(sizeof(kZoomSteps) / sizeof(kZoomSteps[0])) - 1; i >= 0; --i) {
        if (kZoomSteps[i] < cur) {
            applyZoomPercent(kZoomSteps[i]);
            return;
        }
    }
}

void ShellController::zoomReset()
{
    applyZoomPercent(100);
}

void ShellController::applySavedZoom(Tab &tab)
{
    if (!tab.internal.isEmpty())
        return;
    const QString host = QUrl(tab.url).host().toLower();
    if (host.isEmpty())
        return;
    tab.zoomHost = host;
    const qreal factor = m_store ? m_store->zoomForHost(host) : 1.0;
    const qreal engineNow = tab.engine ? tab.engine->zoom() : factor;
    if (!qFuzzyCompare(factor, tab.zoom) || !qFuzzyCompare(factor, engineNow)) {
        tab.zoom = factor;
        if (tab.engine) {
            m_zoomApplyInProgress = true;
            tab.engine->setZoom(factor);
            m_zoomApplyInProgress = false;
        }
        if (&tab == activeTab())
            emit zoomChanged();
    }
}

// ---------------------------------------------------------------------------
// Fullscreen
// ---------------------------------------------------------------------------

void ShellController::setFullScreenInternal(bool on)
{
    if (!m_window)
        return;
    if (on) {
        if (m_fullScreen)
            return;
        m_wasMaximized = (m_window->windowStates() & Qt::WindowMaximized) != 0
            || m_window->property("maximized").toBool();
        m_fullScreen = true;
        m_window->showFullScreen();
        applyWindowRegion();
        emit fullScreenChanged();
    } else {
        if (!m_fullScreen && m_window->windowStates() != Qt::WindowFullScreen)
            return;
        m_fullScreen = false;
        m_htmlFullScreen = false;
        if (m_wasMaximized) {
            if (m_window->property("maximized").toBool()) {
                m_window->showNormal();
                QScreen *scr = QGuiApplication::screenAt(m_window->geometry().center());
                if (!scr)
                    scr = QGuiApplication::primaryScreen();
                if (scr)
                    m_window->setGeometry(scr->availableGeometry());
            } else {
                m_window->showMaximized();
            }
        } else {
            m_window->showNormal();
        }
        applyWindowRegion();
        emit fullScreenChanged();
    }
    QTimer::singleShot(0, this, [this]() {
        applyWindowRegion();
        refocusActiveContent();
    });
    // Window-state transitions (especially native showFullScreen) can make
    // Qt/Win32 move focus back to the top-level QWindow after the event loop
    // tick, which leaves the WebView2 page blurred and deaf to keyboard
    // input until the user clicks it. Re-assert content focus once more after
    // the transition has settled.
    QTimer::singleShot(60, this, [this]() { refocusActiveContent(); });
}

void ShellController::refocusActiveContent()
{
    if (!m_window || !m_window->isVisible()
        || (m_window->windowState() & Qt::WindowMinimized))
        return;
    Tab *t = activeTab();
    const bool hasWebContent = t && t->engine && t->internal.isEmpty();
    if (!m_window->isActive()) {
        m_window->raise();
        m_window->requestActivate();
    }
    if (hasWebContent && t->engine->isReady())
        t->engine->focus();
}

void ShellController::refocusActiveContentOnActivate()
{
    if (!m_window || !m_window->isVisible()
        || (m_window->windowState() & Qt::WindowMinimized)
        || !m_window->isActive() || chromeOwnsFocus())
        return;
    refocusActiveContent();
}

bool ShellController::chromeOwnsFocus() const
{
    if (!m_window)
        return false;
    // With no chrome control focused Qt reports the window's root item as the
    // active focus item, so only a different item means real QML focus.
    QQuickItem *item = m_window->activeFocusItem();
    return item && item != m_window->contentItem();
}

void ShellController::toggleFullScreen()
{
    if (m_fullScreen)
        exitFullScreen();
    else
        setFullScreenInternal(true);
}

void ShellController::exitFullScreen()
{
    setFullScreenInternal(false);
}

// ---------------------------------------------------------------------------
// Bookmarks
// ---------------------------------------------------------------------------

bool ShellController::isBookmarked() const
{
    const Tab *t = activeTab();
    if (!t || !m_store || !t->internal.isEmpty() || t->url.isEmpty())
        return false;
    return m_store->bookmarkForUrl(t->url).has_value();
}

QVariantList ShellController::bookmarksBar() const
{
    QVariantList out;
    if (!m_store)
        return out;
    for (const BookmarkFolder &f : m_store->folders()) {
        if (f.parentId != 0)
            continue; // nested folders live inside their parent's popup column
        QVariantMap m;
        m.insert(QStringLiteral("type"), QStringLiteral("folder"));
        m.insert(QStringLiteral("id"), f.id);
        m.insert(QStringLiteral("name"), f.name);
        m.insert(QStringLiteral("title"), f.name);
        m.insert(QStringLiteral("parentId"), f.parentId);
        out.append(m);
    }
    for (const Bookmark &b : m_store->bookmarksInFolder(0)) {
        QVariantMap m;
        m.insert(QStringLiteral("type"), QStringLiteral("bookmark"));
        m.insert(QStringLiteral("id"), b.id);
        m.insert(QStringLiteral("title"), b.title);
        m.insert(QStringLiteral("url"), b.url);
        out.append(m);
    }
    return out;
}

bool ShellController::bookmarksBarVisible() const
{
    return m_showBookmarksBar && !bookmarksBar().isEmpty();
}

QVariantList ShellController::folders() const
{
    QVariantList out;
    if (!m_store)
        return out;
    for (const BookmarkFolder &f : m_store->folders()) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), f.id);
        m.insert(QStringLiteral("name"), f.name);
        m.insert(QStringLiteral("parentId"), f.parentId);
        m.insert(QStringLiteral("depth"), m_store->folderDepth(f.id));
        m.insert(QStringLiteral("path"), m_store->folderPath(f.id));
        out.append(m);
    }
    return out;
}

void ShellController::openBookmarkDialog()
{
    Tab *t = activeTab();
    if (!t || t->internal != QString() || t->url.isEmpty())
        return;
    m_bookmarkDialogUrl = t->url;
    m_bookmarkDialogEditId = 0;
    m_bookmarkDialogFolderId = 0;
    m_bookmarkDialogTitle = t->title.isEmpty() ? titleForUrl(t->url) : t->title;
    if (m_store) {
        if (const auto existing = m_store->bookmarkForUrl(t->url)) {
            m_bookmarkDialogEditId = existing->id;
            m_bookmarkDialogTitle = existing->title;
            m_bookmarkDialogFolderId = existing->folderId;
        }
    }
    m_bookmarkDialogVisible = true;
    emit bookmarkDialogChanged();
}

void ShellController::closeBookmarkDialog()
{
    if (!m_bookmarkDialogVisible)
        return;
    m_bookmarkDialogVisible = false;
    emit bookmarkDialogChanged();
}

void ShellController::saveBookmark(const QString &title, const QString &url, int folderId)
{
    if (!m_store)
        return;
    QString finalUrl = url.trimmed();
    if (finalUrl.isEmpty())
        finalUrl = m_bookmarkDialogUrl;
    if (!finalUrl.isEmpty() && !finalUrl.contains(QStringLiteral("://"))
        && !finalUrl.startsWith(QLatin1String("about:")))
        finalUrl = QStringLiteral("https://") + finalUrl;
    if (finalUrl.isEmpty())
        return;
    const QString finalTitle = title.trimmed().isEmpty() ? finalUrl : title.trimmed();
    if (m_bookmarkDialogEditId > 0)
        m_store->updateBookmark(m_bookmarkDialogEditId, finalTitle, finalUrl, folderId);
    else
        m_store->upsertBookmark(finalTitle, finalUrl, folderId);
    closeBookmarkDialog();
    emit bookmarksChanged();
}

void ShellController::deleteBookmark(int id)
{
    if (m_store)
        m_store->removeBookmark(id);
    if (m_bookmarkDialogEditId == id)
        closeBookmarkDialog();
    emit bookmarksChanged();
}

int ShellController::createFolder(const QString &name, int parentId)
{
    const int id = m_store ? m_store->addFolder(name, parentId) : 0;
    if (id > 0)
        emit bookmarksChanged();
    return id;
}

bool ShellController::renameFolder(int id, const QString &name)
{
    if (!m_store || !m_store->renameFolder(id, name))
        return false;
    emit bookmarksChanged();
    return true;
}

bool ShellController::moveFolder(int id, int parentId)
{
    if (!m_store || !m_store->moveFolder(id, parentId))
        return false;
    emit bookmarksChanged();
    return true;
}

bool ShellController::deleteFolder(int id)
{
    if (!m_store || !m_store->removeFolder(id))
        return false;
    if (m_bookmarkDialogFolderId == id)
        m_bookmarkDialogFolderId = 0;
    emit bookmarksChanged();
    return true;
}

QVariantList ShellController::folderMoveTargets(int id) const
{
    QVariantList out;
    QVariantMap root;
    root.insert(QStringLiteral("id"), 0);
    root.insert(QStringLiteral("name"), QStringLiteral("书签栏"));
    root.insert(QStringLiteral("path"), QStringLiteral("书签栏"));
    root.insert(QStringLiteral("depth"), 0);
    out.append(root);
    if (!m_store)
        return out;
    for (const BookmarkFolder &f : m_store->folders()) {
        if (f.id == id || (id > 0 && m_store->folderInSubtree(f.id, id)))
            continue;
        QVariantMap m;
        m.insert(QStringLiteral("id"), f.id);
        m.insert(QStringLiteral("name"), f.name);
        m.insert(QStringLiteral("path"), m_store->folderPath(f.id));
        m.insert(QStringLiteral("depth"), m_store->folderDepth(f.id));
        out.append(m);
    }
    return out;
}

QVariantList ShellController::bookmarksInFolder(int folderId)
{
    QVariantList out;
    if (!m_store)
        return out;
    for (const BookmarkFolder &f : m_store->childFolders(folderId)) {
        QVariantMap m;
        m.insert(QStringLiteral("type"), QStringLiteral("folder"));
        m.insert(QStringLiteral("id"), f.id);
        m.insert(QStringLiteral("title"), f.name);
        m.insert(QStringLiteral("name"), f.name);
        m.insert(QStringLiteral("parentId"), f.parentId);
        m.insert(QStringLiteral("childCount"), m_store->childFolders(f.id).size()
                                               + m_store->bookmarksInFolder(f.id).size());
        out.append(m);
    }
    for (const Bookmark &b : m_store->bookmarksInFolder(folderId)) {
        QVariantMap m;
        m.insert(QStringLiteral("type"), QStringLiteral("bookmark"));
        m.insert(QStringLiteral("id"), b.id);
        m.insert(QStringLiteral("title"), b.title);
        m.insert(QStringLiteral("url"), b.url);
        m.insert(QStringLiteral("folderId"), b.folderId);
        if (!m_favicons.isEmpty())
            m.insert(QStringLiteral("favicon"), m_favicons.value(QUrl(b.url).host().toLower()));
        out.append(m);
    }
    return out;
}

QVariantList ShellController::allBookmarks() const
{
    QVariantList out;
    if (!m_store)
        return out;
    for (const Bookmark &b : m_store->bookmarks()) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), b.id);
        m.insert(QStringLiteral("title"), b.title.isEmpty() ? b.url : b.title);
        m.insert(QStringLiteral("url"), b.url);
        m.insert(QStringLiteral("host"), QUrl(b.url).host());
        m.insert(QStringLiteral("folderId"), b.folderId);
        m.insert(QStringLiteral("folderName"),
                 b.folderId == 0 ? QStringLiteral("书签栏") : m_store->folderPath(b.folderId));
        m.insert(QStringLiteral("createdAt"), b.createdAt);
        m.insert(QStringLiteral("favicon"),
                 m_favicons.value(QUrl(b.url).host().toLower()));
        out.append(m);
    }
    return out;
}

void ShellController::openBookmarkEditor(int id)
{
    if (!m_store || id <= 0)
        return;
    for (const Bookmark &b : m_store->bookmarks()) {
        if (b.id != id)
            continue;
        m_bookmarkDialogTitle = b.title;
        m_bookmarkDialogUrl = b.url;
        m_bookmarkDialogFolderId = b.folderId;
        m_bookmarkDialogEditId = b.id;
        m_bookmarkDialogVisible = true;
        emit bookmarkDialogChanged();
        return;
    }
}

void ShellController::newBookmark()
{
    m_bookmarkDialogTitle.clear();
    m_bookmarkDialogUrl.clear();
    m_bookmarkDialogFolderId = 0;
    m_bookmarkDialogEditId = 0;
    m_bookmarkDialogVisible = true;
    emit bookmarkDialogChanged();
}

// ---------------------------------------------------------------------------
// History / omnibox suggestions (M5)
// ---------------------------------------------------------------------------

void ShellController::recordHistoryVisit(Tab &tab)
{
    if (!m_store || tab.url.isEmpty())
        return;
    const QUrl u(tab.url);
    const QString scheme = u.scheme().toLower();
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https")
        && scheme != QLatin1String("file"))
        return;
    const QString title = tab.title.isEmpty() ? titleForUrl(tab.url) : tab.title;
    m_store->addHistoryVisit(tab.url, title);
    m_store->trimHistory(m_historyMaxItems);
    emit historyStoreChanged();
}

QVariantList ShellController::history() const
{
    QVariantList out;
    if (!m_store)
        return out;
    for (const HistoryEntry &h : m_store->history(500)) {
        const QString host = QUrl(h.url).host();
        QVariantMap m;
        m.insert(QStringLiteral("url"), h.url);
        m.insert(QStringLiteral("title"), h.title.isEmpty() ? h.url : h.title);
        m.insert(QStringLiteral("host"), host);
        m.insert(QStringLiteral("visitCount"), h.visitCount);
        m.insert(QStringLiteral("firstVisit"), h.firstVisit);
        m.insert(QStringLiteral("lastVisit"), h.lastVisit);
        m.insert(QStringLiteral("favicon"), m_favicons.value(host.toLower()));
        out.append(m);
    }
    return out;
}

void ShellController::requestHighResFavicon(int tabId, const QString &host,
                                            const QString &pageUrl)
{
    if (!m_faviconFetcher)
        return;
    const QString h = host.trimmed().toLower();
    if (h.isEmpty() || m_faviconUpgradeTried.contains(h))
        return;
    const QUrl page(pageUrl);
    if (!page.isValid() || page.host().isEmpty()
        || (page.scheme() != QLatin1String("http")
            && page.scheme() != QLatin1String("https")))
        return;
    m_faviconUpgradeTried.insert(h);
    Tab *tab = tabById(tabId);
    WebView2Engine *engine = tab && tab->engine ? tab->engine : nullptr;
    if (!engine) {
        m_faviconFetcher->request(h, page);
        return;
    }
    QPointer<ShellController> self(this);
    engine->executeScript(tb::faviconCandidatesScript(),
                          [self, h, page](const QString &raw, bool ok) {
        if (!self || !self->m_faviconFetcher)
            return;
        QJsonArray declared;
        if (ok) {
            const QJsonValue value = tb::decodeExecuteScriptResult(raw);
            if (value.isArray())
                declared = value.toArray();
        }
        self->m_faviconFetcher->request(h, page, declared);
    });
}

void ShellController::upgradeTopSiteFavicons()
{
    if (!m_faviconFetcher || !m_store || !m_store->isOpen())
        return;
    auto bestForDomain = [this](const QString &domain) {
        QString best = m_favicons.value(domain);
        const QString suffix = QLatin1Char('.') + domain;
        for (auto it = m_favicons.constBegin(); it != m_favicons.constEnd(); ++it) {
            const QString key = it.key();
            if (key != domain && !key.endsWith(suffix))
                continue;
            if (tb::faviconPixelDimension(it.value())
                > tb::faviconPixelDimension(best))
                best = it.value();
        }
        return best;
    };
    for (const QVariant &v : topSites()) {
        const QVariantMap site = v.toMap();
        const QString domain = site.value(QStringLiteral("domain")).toString().toLower();
        if (domain.isEmpty() || m_faviconUpgradeTried.contains(domain))
            continue;
        if (!tb::faviconIsLowRes(bestForDomain(domain)))
            continue;
        const QUrl page(site.value(QStringLiteral("url")).toString());
        if (!page.isValid() || page.host().isEmpty())
            continue;
        m_faviconUpgradeTried.insert(domain);
        // Store under the registrable domain; topSites() picks the sharpest
        // icon across the domain and all its subdomains.
        m_faviconFetcher->request(domain, page);
    }
}

QVariantList ShellController::topSites() const
{
    QVariantList out;
    if (!m_store)
        return out;
    struct SiteAgg {
        QString key;
        QString domain;
        QString title;
        QString rootUrl;
        QString favicon;
        qint64 lastVisit = 0;
        double score = 0.0;
    };
    QVector<SiteAgg> sites;
    QHash<QString, int> siteIndex;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const HistoryEntry &h : m_store->history(400)) {
        const QUrl u(h.url);
        const QString host = u.host();
        const QString scheme = u.scheme().toLower();
        if (host.isEmpty()
            || (scheme != QLatin1String("http") && scheme != QLatin1String("https")))
            continue;
        if (tb::isSearchEngineDomain(host))
            continue;
        const QString domain = tb::parentSiteDomain(host);
        if (domain.isEmpty())
            continue;
        const int port = u.port();
        const bool defaultPort = port <= 0 || port == 80 || port == 443;
        const QString authority = defaultPort ? domain
                                              : domain + QStringLiteral(":") + QString::number(port);
        const QString key = authority.toLower();
        int idx = siteIndex.value(key, -1);
        if (idx < 0) {
            if (sites.size() >= 7)
                continue;
            SiteAgg a;
            a.key = authority;
            a.domain = domain;
            a.title = defaultPort ? tb::siteDisplayName(domain) : authority;
            a.rootUrl = scheme + QStringLiteral("://") + authority + QStringLiteral("/");
            sites.append(a);
            idx = sites.size() - 1;
            siteIndex.insert(key, idx);
        }
        SiteAgg &a = sites[idx];
        a.score += tb::historyFrecency(h.visitCount, h.lastVisit, now);
        if (h.lastVisit > a.lastVisit)
            a.lastVisit = h.lastVisit;
        const QString hostFavicon = m_favicons.value(host.toLower());
        if (!hostFavicon.isEmpty()
            && tb::faviconPixelDimension(hostFavicon)
                   > tb::faviconPixelDimension(a.favicon))
            a.favicon = hostFavicon;
    }
    for (const SiteAgg &a : sites) {
        QVariantMap m;
        m.insert(QStringLiteral("url"), a.rootUrl);
        m.insert(QStringLiteral("domain"), a.domain);
        m.insert(QStringLiteral("title"), a.title);
        m.insert(QStringLiteral("host"), a.key);
        // Pick the sharpest stored icon across this host, its domain and any
        // sibling subdomain (www. vs space. vs the bare domain).
        QString favicon = a.favicon;
        const QString domain = a.domain.toLower();
        auto consider = [&favicon](const QString &candidate) {
            if (candidate.isEmpty())
                return;
            if (favicon.isEmpty()
                || tb::faviconPixelDimension(candidate)
                       > tb::faviconPixelDimension(favicon))
                favicon = candidate;
        };
        consider(m_favicons.value(domain));
        for (auto it = m_favicons.constBegin(); it != m_favicons.constEnd(); ++it) {
            const QString key = it.key();
            if (key == domain || key.endsWith(QLatin1Char('.') + domain))
                consider(it.value());
        }
        m.insert(QStringLiteral("favicon"), favicon);
        out.append(m);
    }
    return out;
}

void ShellController::removeHistory(const QString &url)
{
    if (!m_store || url.isEmpty())
        return;
    m_store->removeHistory(url);
    emit historyStoreChanged();
}

void ShellController::removeTopSite(const QString &host)
{
    if (!m_store || host.isEmpty())
        return;
    const QString target = host.toLower();
    auto matches = [&target](const QUrl &u) {
        const QString h = u.host().toLower();
        if (h.isEmpty())
            return false;
        if (h == target)
            return true;
        const QString domain = tb::parentSiteDomain(h);
        const int port = u.port();
        const bool defaultPort = port <= 0 || port == 80 || port == 443;
        const QString authority = (domain + (defaultPort ? QString()
                                                        : QStringLiteral(":") + QString::number(port))).toLower();
        return authority == target || domain == target;
    };
    const QList<HistoryEntry> entries = m_store->history(100000);
    for (const HistoryEntry &h : entries) {
        if (matches(QUrl(h.url)))
            m_store->removeHistory(h.url);
    }
    emit historyStoreChanged();
    showStatus(QStringLiteral("已从常用站点移除 ")
               + tb::siteDisplayName(target.section(QLatin1Char(':'), 0, 0)));
}

void ShellController::clearHistory()
{
    if (m_store) {
        m_store->clearHistory();
        m_store->clearSearchHistory();
    }
    emit historyStoreChanged();
}

// ---------------------------------------------------------------------------
// Password manager / cookie import (12.3)
// ---------------------------------------------------------------------------

QVariantList ShellController::passwords() const
{
    QVariantList out;
    if (!m_store)
        return out;
    for (const PasswordEntry &e : m_store->passwords()) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), e.id);
        m.insert(QStringLiteral("host"), e.host);
        m.insert(QStringLiteral("username"), e.username);
        m.insert(QStringLiteral("note"), e.note);
        m.insert(QStringLiteral("updatedAt"), e.updatedAt);
        out.append(m);
    }
    return out;
}

QString ShellController::encryptSecret(const QString &plain) const
{
    static const QByteArray kEntropy("BreezerPasswords");
    const QByteArray blob = tb::dpapiProtect(plain.toUtf8(), kEntropy);
    if (blob.isEmpty())
        return QString();
    return QString::fromLatin1(blob.toBase64());
}

QString ShellController::decryptSecret(const QString &enc) const
{
    static const QByteArray kEntropy("BreezerPasswords");
    const auto plain = tb::dpapiUnprotect(QByteArray::fromBase64(enc.toLatin1()), kEntropy);
    if (!plain)
        return QString();
    return QString::fromUtf8(*plain);
}

void ShellController::addPassword(const QString &host, const QString &username,
                                  const QString &password, const QString &note)
{
    if (!m_store) {
        showStatus(QStringLiteral("数据库未打开"));
        return;
    }
    const QString h = normalizeCredentialHost(host);
    if (h.isEmpty() || password.isEmpty()) {
        showStatus(QStringLiteral("主机与密码不能为空"));
        return;
    }
    const QString enc = encryptSecret(password);
    if (enc.isEmpty()) {
        showStatus(QStringLiteral("密码加密失败"));
        return;
    }
    m_store->upsertPassword(h, username.trimmed(), enc, note.trimmed());
    emit passwordsChanged();
    showStatus(QStringLiteral("已保存 ") + h + QStringLiteral(" 的密码"));
}

void ShellController::removePassword(int id)
{
    if (!m_store)
        return;
    m_store->removePassword(id);
    emit passwordsChanged();
    showStatus(QStringLiteral("已删除保存的密码"));
}

QString ShellController::generatePassword()
{
    return tb::generatePassword(20);
}

void ShellController::setPasswordAutofill(bool on)
{
    if (m_passwordAutofill == on)
        return;
    m_passwordAutofill = on;
    saveSetting(QStringLiteral("browser.passwordAutofill"), on);
    emit settingsChanged();
}

void ShellController::maybeAutoFillPassword(Tab &tab)
{
    if (!m_passwordAutofill || !m_store || !tab.engine || tab.url.isEmpty())
        return;
    const QUrl u(tab.url);
    if (u.scheme() != QLatin1String("http") && u.scheme() != QLatin1String("https"))
        return;
    const QString host = u.host().toLower();
    if (host.isEmpty())
        return;
    const QList<PasswordEntry> entries = m_store->passwordsForHost(host);
    if (entries.isEmpty())
        return;
    const QString pass = decryptSecret(entries.first().encryptedPassword);
    if (pass.isEmpty())
        return;
    tab.engine->executeScript(passwordFillScript(entries.first().username, pass), nullptr);
}

void ShellController::importEdgePasswords()
{
    if (!m_store)
        return;
    const QString dir = edgeUserDataDir();
    if (dir.isEmpty() || !QDir(dir).exists()) {
        showStatus(QStringLiteral("未找到 Edge 用户数据目录"));
        return;
    }
    int v20 = 0;
    int failed = 0;
    QString error;
    const QList<tb::ImportedCredential> creds =
        tb::readEdgePasswords(dir, &v20, &failed, &error);
    int imported = 0;
    for (const tb::ImportedCredential &c : creds) {
        const QString enc = encryptSecret(c.password);
        if (enc.isEmpty())
            continue;
        if (m_store->upsertPassword(c.host, c.username, enc,
                                    QStringLiteral("导入自 Edge")))
            ++imported;
    }
    emit passwordsChanged();
    if (imported == 0 && creds.isEmpty()) {
        showStatus(QStringLiteral("Edge 密码导入：没有可导入的条目")
                   + (error.isEmpty() ? QString() : QStringLiteral("（") + error + QStringLiteral("）"))
                   + (v20 > 0 ? QStringLiteral("；%1 条为 v20 App-Bound 加密，请从 Edge 导出 CSV 后导入").arg(v20)
                              : QString()));
        return;
    }
    QString msg = QStringLiteral("已从 Edge 导入 %1 条密码").arg(imported);
    if (v20 > 0)
        msg += QStringLiteral("；跳过 %1 条 v20（请用 Edge 导出 CSV 再导入）").arg(v20);
    if (failed > 0)
        msg += QStringLiteral("；%1 条解密失败").arg(failed);
    showStatus(msg);
}

void ShellController::importPasswordsFile()
{
    if (!m_store)
        return;
    openPicker(QStringLiteral("open"), QStringLiteral("导入密码 CSV"), QStringLiteral("*.csv"),
               QString(), QString(), QString(), QStringLiteral("importPasswords"));
}

void ShellController::importPasswordsPath(const QString &path)
{
    if (!m_store || path.isEmpty())
        return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        showStatus(QStringLiteral("无法读取文件：") + path);
        return;
    }
    const QList<tb::ImportedCredential> creds = tb::parsePasswordCsv(f.readAll());
    int imported = 0;
    for (const tb::ImportedCredential &c : creds) {
        const QString enc = encryptSecret(c.password);
        if (enc.isEmpty())
            continue;
        if (m_store->upsertPassword(c.host, c.username, enc,
                                    QStringLiteral("导入自 CSV")))
            ++imported;
    }
    emit passwordsChanged();
    showStatus(imported > 0 ? QStringLiteral("已从 CSV 导入 %1 条密码").arg(imported)
                            : QStringLiteral("CSV 中没有可导入的密码"));
}

void ShellController::importEdgeCookies()
{
    const QString dir = edgeUserDataDir();
    if (dir.isEmpty() || !QDir(dir).exists()) {
        showStatus(QStringLiteral("未找到 Edge 用户数据目录"));
        return;
    }
    int v20 = 0;
    QString error;
    const QList<tb::ImportedCookie> cookies = tb::readEdgeCookies(dir, &v20, &error);
    if (cookies.isEmpty()) {
        showStatus(QStringLiteral("Edge Cookie 导入失败：")
                   + (error.isEmpty() ? QStringLiteral("没有可导入的 Cookie（v20 跳过 %1 条）").arg(v20)
                                      : error)
                   + QStringLiteral("；可先从 Edge 导出 cookies.txt（Netscape 格式）再导入"));
        return;
    }
    QVariantList list;
    for (const tb::ImportedCookie &c : cookies) {
        QVariantMap m;
        m.insert(QStringLiteral("name"), c.name);
        m.insert(QStringLiteral("value"), c.value);
        m.insert(QStringLiteral("domain"), c.domain);
        m.insert(QStringLiteral("path"), c.path);
        m.insert(QStringLiteral("secure"), c.secure);
        m.insert(QStringLiteral("httpOnly"), c.httpOnly);
        m.insert(QStringLiteral("sameSite"), c.sameSite);
        m.insert(QStringLiteral("expires"), double(c.expires));
        list.append(m);
    }
    WebView2Engine *target = activeEngine();
    if (!target) {
        for (Tab &t : m_tabs) {
            if (t.engine) {
                target = t.engine;
                break;
            }
        }
    }
    if (target)
        target->addCookies(list);
    else
        m_pendingCookies.append(list);
    QString msg = QStringLiteral("已从 Edge 导入 %1 条 Cookie").arg(cookies.size());
    if (v20 > 0)
        msg += QStringLiteral("；跳过 %1 条 v20").arg(v20);
    showStatus(msg);
}

void ShellController::importCookiesFile()
{
    openPicker(QStringLiteral("open"), QStringLiteral("导入 Cookie 文件"),
               QStringLiteral("*.txt;*.cookies"), QString(), QString(), QString(),
               QStringLiteral("importCookies"));
}

void ShellController::importCookiesPath(const QString &path)
{
    if (path.isEmpty())
        return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        showStatus(QStringLiteral("无法读取文件：") + path);
        return;
    }
    const QList<tb::ImportedCookie> cookies = tb::parseNetscapeCookies(f.readAll());
    if (cookies.isEmpty()) {
        showStatus(QStringLiteral("文件中没有可导入的 Cookie（需要 Netscape cookies.txt 格式）"));
        return;
    }
    QVariantList list;
    for (const tb::ImportedCookie &c : cookies) {
        QVariantMap m;
        m.insert(QStringLiteral("name"), c.name);
        m.insert(QStringLiteral("value"), c.value);
        m.insert(QStringLiteral("domain"), c.domain);
        m.insert(QStringLiteral("path"), c.path);
        m.insert(QStringLiteral("secure"), c.secure);
        m.insert(QStringLiteral("httpOnly"), c.httpOnly);
        m.insert(QStringLiteral("sameSite"), c.sameSite);
        m.insert(QStringLiteral("expires"), double(c.expires));
        list.append(m);
    }
    WebView2Engine *target = activeEngine();
    if (!target) {
        for (Tab &t : m_tabs) {
            if (t.engine) {
                target = t.engine;
                break;
            }
        }
    }
    if (target)
        target->addCookies(list);
    else
        m_pendingCookies.append(list);
    showStatus(QStringLiteral("已导入 %1 条 Cookie").arg(cookies.size()));
}

QVariantList ShellController::searchHistoryRows()
{
    QVariantList out;
    if (!m_store)
        return out;
    for (const SearchTerm &t : m_store->searchHistory(20)) {
        QVariantMap m;
        m.insert(QStringLiteral("kind"), QStringLiteral("searchhistory"));
        m.insert(QStringLiteral("title"), t.term);
        m.insert(QStringLiteral("url"), tb::searchUrl(t.term, m_searchEngine));
        m.insert(QStringLiteral("subtitle"), QString());
        m.insert(QStringLiteral("tabIndex"), -1);
        out.append(m);
    }
    return out;
}

void ShellController::removeSearchHistoryTerm(const QString &term)
{
    if (!m_store || term.trimmed().isEmpty())
        return;
    if (m_store->removeSearchTerm(term))
        emit historyStoreChanged();
}

QVariantList ShellController::omniboxSuggestions(const QString &text)
{
    QVariantList out;
    const QString q = text.trimmed();
    auto add = [&out](const QString &kind, const QString &title, const QString &url,
                      const QString &subtitle, int tabIndex = -1) {
        QVariantMap m;
        m.insert(QStringLiteral("kind"), kind);
        m.insert(QStringLiteral("title"), title);
        m.insert(QStringLiteral("url"), url);
        m.insert(QStringLiteral("subtitle"), subtitle);
        m.insert(QStringLiteral("tabIndex"), tabIndex);
        out.append(m);
    };
    auto isSearchTarget = [](const QString &u) {
        return u.contains(QLatin1String("bing.com/search"))
            || u.contains(QLatin1String("baidu.com/s?"))
            || u.contains(QLatin1String("google.com/search"))
            || u.contains(QLatin1String("duckduckgo.com/?"));
    };
    if (!q.isEmpty()) {
        QString keywordLabel;
        const QString keywordUrl = tb::keywordSearchUrl(q, &keywordLabel, nullptr);
        const QString target = !keywordUrl.isEmpty()
            ? keywordUrl
            : tb::normalizeOmniboxInput(q, m_searchEngine);
        add(QStringLiteral("search"), q, target,
            !keywordUrl.isEmpty()
                ? QStringLiteral("在 %1 搜索").arg(keywordLabel)
                : (isSearchTarget(target) ? QStringLiteral("搜索") : QStringLiteral("打开")));
    }
    QSet<QString> seen;
    if (!q.isEmpty()) {
        int added = 0;
        for (int i = 0; i < m_tabs.size() && added < 3; ++i) {
            const Tab &t = m_tabs.at(i);
            const QString url = t.internal.isEmpty() ? t.url : tb::internalUrlForPage(t.internal);
            if (url.isEmpty() || seen.contains(url))
                continue;
            if (!tb::omniboxTextMatches(q, t.title, url))
                continue;
            seen.insert(url);
            add(QStringLiteral("tab"), t.title.isEmpty() ? titleForUrl(url) : t.title, url,
                QStringLiteral("标签页"), i);
            ++added;
        }
        if (m_store) {
            added = 0;
            for (const Bookmark &b : m_store->bookmarks()) {
                if (added >= 2)
                    break;
                if (seen.contains(b.url) || !tb::omniboxTextMatches(q, b.title, b.url))
                    continue;
                seen.insert(b.url);
                add(QStringLiteral("bookmark"), b.title.isEmpty() ? b.url : b.title, b.url,
                    QStringLiteral("书签"));
                ++added;
            }
        }
    } else {
        int added = 0;
        for (const ClosedTab &c : m_closedTabs) {
            if (added >= 3)
                break;
            if (c.url.isEmpty() || seen.contains(c.url))
                continue;
            seen.insert(c.url);
            add(QStringLiteral("closed"), c.title.isEmpty() ? titleForUrl(c.url) : c.title,
                c.url, QStringLiteral("最近关闭"));
            ++added;
        }
    }
    if (m_store) {
        const int searchLimit = 3;
        int addedSearches = 0;
        const QString lowerQuery = q.toLower();
        for (const SearchTerm &t : m_store->searchHistory(200)) {
            if (addedSearches >= searchLimit)
                break;
            if (!q.isEmpty()) {
                if (t.term.toLower() == lowerQuery)
                    continue;
                if (!t.term.toLower().contains(lowerQuery))
                    continue;
            }
            const QString searchTarget = tb::searchUrl(t.term, m_searchEngine);
            if (seen.contains(searchTarget))
                continue;
            seen.insert(searchTarget);
            add(QStringLiteral("searchhistory"), t.term, searchTarget,
                q.isEmpty() ? QStringLiteral("最近搜索") : QStringLiteral("搜索历史"));
            ++addedSearches;
        }
    }
    if (m_store) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        struct Candidate {
            HistoryEntry entry;
            double score = 0.0;
        };
        QVector<Candidate> candidates;
        for (const HistoryEntry &h : m_store->history(500)) {
            if (seen.contains(h.url))
                continue;
            if (!q.isEmpty() && !tb::omniboxTextMatches(q, h.title, h.url))
                continue;
            candidates.append({h, tb::historyFrecency(h.visitCount, h.lastVisit, now)});
        }
        std::sort(candidates.begin(), candidates.end(),
                  [](const Candidate &a, const Candidate &b) { return a.score > b.score; });
        const int limit = q.isEmpty() ? 6 : 5;
        int added = 0;
        for (const Candidate &c : candidates) {
            if (added >= limit)
                break;
            const QString host = QUrl(c.entry.url).host();
            const QString subtitle = q.isEmpty()
                ? (host.isEmpty() ? QStringLiteral("历史记录") : host)
                : QStringLiteral("历史记录");
            add(QStringLiteral("history"),
                c.entry.title.isEmpty() ? titleForUrl(c.entry.url) : c.entry.title,
                c.entry.url, subtitle);
            ++added;
        }
    }
    if (!q.isEmpty() && out.size() > 10)
        out = out.mid(0, 10);
    return out;
}

void ShellController::requestOmniboxSuggestions(const QString &text)
{
    if (!m_suggestProvider)
        return;
    QString query;
    if (!m_searchSuggestions
        || !tb::suggestQueryForInput(text, m_searchEngine, &query)) {
        m_suggestProvider->cancel();
        return;
    }
    m_suggestProvider->request(m_searchEngine, query);
}

void ShellController::openSuggestion(const QString &kind, const QString &url, int tabIndex,
                                     bool newTabRequested, const QString &title)
{
    if (kind == QLatin1String("tab") && tabIndex >= 0 && tabIndex < m_tabs.size()) {
        selectTab(tabIndex);
        return;
    }
    if (url.isEmpty())
        return;
    if (m_store) {
        QString term;
        if ((kind == QLatin1String("suggest") || kind == QLatin1String("searchhistory"))
            && !title.isEmpty()) {
            m_store->addSearchTerm(title);
        } else if (kind == QLatin1String("search") && !title.isEmpty()
                   && tb::searchQueryForInput(title, m_searchEngine, &term)) {
            m_store->addSearchTerm(term);
        }
    }
    if (newTabRequested)
        newTab(url);
    else
        openUrl(url);
}

QVariantList ShellController::accentPalette() const
{
    QVariantList out;
    for (const AccentToken &a : accentTokens()) {
        QVariantMap m;
        m.insert(QStringLiteral("name"), QString::fromLatin1(a.name));
        m.insert(QStringLiteral("color"), QString::fromLatin1(a.color));
        m.insert(QStringLiteral("onColor"), QString::fromLatin1(a.onColor));
        out.append(m);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Downloads
// ---------------------------------------------------------------------------

QVariantList ShellController::downloads() const
{
    QVector<QString> queue;
    if (g_downloadManager)
        queue = g_downloadManager->queuedKeys();
    QVariantList out;
    for (const QVariantMap &entry : m_downloads) {
        QVariantMap m = entry;
        m.insert(QStringLiteral("canMoveUp"), false);
        m.insert(QStringLiteral("canMoveDown"), false);
        m.insert(QStringLiteral("canPin"), false);
        m.insert(QStringLiteral("queueIndex"), -1);
        if (m.value(QStringLiteral("state")).toString() == QLatin1String("queued")) {
            const int pos = queue.indexOf(m.value(QStringLiteral("key")).toString());
            if (pos >= 0) {
                m.insert(QStringLiteral("queueIndex"), pos);
                m.insert(QStringLiteral("canMoveUp"), pos > 0);
                m.insert(QStringLiteral("canMoveDown"), pos < queue.size() - 1);
                m.insert(QStringLiteral("canPin"), pos > 0);
            }
        }
        out.append(m);
    }
    return out;
}

int ShellController::activeDownloadCount() const
{
    int count = 0;
    for (const QVariantMap &m : m_downloads) {
        const QString s = m.value(QStringLiteral("state")).toString();
        if (s == QLatin1String("active") || s == QLatin1String("queued")
            || s == QLatin1String("probing"))
            ++count;
    }
    return count;
}

void ShellController::setTransferPanelVisible(bool visible)
{
    if (m_transferPanelVisible == visible)
        return;
    m_transferPanelVisible = visible;
    emit transferPanelChanged();
}

void ShellController::toggleTransferPanel()
{
    setTransferPanelVisible(!m_transferPanelVisible);
}

void ShellController::showTransferPanel()
{
    if (m_transferHideTimer)
        m_transferHideTimer->stop();
    setTransferPanelVisible(true);
}

void ShellController::hideTransferPanel()
{
    if (m_transferHideTimer)
        m_transferHideTimer->stop();
    setTransferPanelVisible(false);
}

void ShellController::scheduleTransferAutoHide()
{
    if (!m_transferHideTimer)
        return;
    bool inFlight = false;
    for (const QVariantMap &m : m_downloads) {
        const QString s = m.value(QStringLiteral("state")).toString();
        if (s == QLatin1String("active") || s == QLatin1String("queued")
            || s == QLatin1String("probing") || s == QLatin1String("paused")) {
            inFlight = true;
            break;
        }
    }
    if (inFlight || !m_transferPanelVisible) {
        m_transferHideTimer->stop();
        return;
    }
    // All queued/active jobs finished: keep the completion result on screen
    // briefly, then withdraw the floating panel automatically.
    m_transferHideTimer->start(3500);
}

void ShellController::updateTaskbarProgress()
{
    if (!m_window)
        return;
    HWND hwnd = reinterpret_cast<HWND>(m_window->winId());
    if (!hwnd)
        return;
    static ITaskbarList3 *taskbar = nullptr;
    if (!taskbar) {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (SUCCEEDED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&taskbar)))
            && taskbar) {
            if (FAILED(taskbar->HrInit())) {
                taskbar->Release();
                taskbar = nullptr;
            }
        }
    }
    if (!taskbar)
        return;
    qint64 received = 0;
    qint64 total = 0;
    bool anyActive = false;
    bool anyPaused = false;
    for (const QVariantMap &m : m_downloads) {
        const QString s = m.value(QStringLiteral("state")).toString();
        if (s == QLatin1String("active") || s == QLatin1String("queued")
            || s == QLatin1String("probing")) {
            anyActive = true;
        } else if (s == QLatin1String("paused")) {
            anyPaused = true;
        } else {
            continue;
        }
        received += m.value(QStringLiteral("received")).toLongLong();
        total += m.value(QStringLiteral("total")).toLongLong();
    }
    if (anyActive) {
        if (total > 0) {
            taskbar->SetProgressState(hwnd, TBPF_NORMAL);
            taskbar->SetProgressValue(hwnd, static_cast<ULONGLONG>(qMax<qint64>(0, received)),
                                      static_cast<ULONGLONG>(total));
        } else {
            taskbar->SetProgressState(hwnd, TBPF_INDETERMINATE);
        }
    } else if (anyPaused) {
        if (total > 0) {
            taskbar->SetProgressState(hwnd, TBPF_PAUSED);
            taskbar->SetProgressValue(hwnd, static_cast<ULONGLONG>(qMax<qint64>(0, received)),
                                      static_cast<ULONGLONG>(total));
        } else {
            taskbar->SetProgressState(hwnd, TBPF_PAUSED);
        }
    } else {
        taskbar->SetProgressState(hwnd, TBPF_NOPROGRESS);
    }
}

int ShellController::updateDownloadEntry(const QString &key,
                                         const std::function<void(QVariantMap &)> &mutate)
{
    for (int i = 0; i < m_downloads.size(); ++i) {
        if (m_downloads[i].value(QStringLiteral("key")).toString() == key) {
            mutate(m_downloads[i]);
            return i;
        }
    }
    return -1;
}

QVariantMap ShellController::downloadEntry(const QString &key) const
{
    for (const QVariantMap &m : m_downloads) {
        if (m.value(QStringLiteral("key")).toString() == key)
            return m;
    }
    return QVariantMap();
}

void ShellController::persistDownloadEntry(const QVariantMap &entry, bool force)
{
    if (!g_store || !g_store->isOpen())
        return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!force && now - m_lastDownloadPersistMs < 2000)
        return;
    m_lastDownloadPersistMs = now;
    const QString state = entry.value(QStringLiteral("state")).toString();
    const bool finished = state == QLatin1String("done") || state == QLatin1String("failed")
        || state == QLatin1String("canceled");
    g_store->recordDownload(entry.value(QStringLiteral("url")).toString(),
                            entry.value(QStringLiteral("key")).toString(),
                            entry.value(QStringLiteral("total")).toLongLong(),
                            entry.value(QStringLiteral("received")).toLongLong(), state,
                            entry.value(QStringLiteral("engine")).toString(),
                            entry.value(QStringLiteral("error")).toString(),
                            finished ? now : 0);
}

void ShellController::onDownloadEvent(const QJsonObject &ev)
{
    const QString kind = ev.value(QStringLiteral("kind")).toString();
    const QString key = ev.value(QStringLiteral("key")).toString();
    g_downloadEvents.append(ev);
    while (g_downloadEvents.size() > 400)
        g_downloadEvents.removeFirst();
    if (kind == QLatin1String("download-queue")) {
        emit downloadsChanged();
        return;
    }
    if (kind == QLatin1String("download-progress")) {
        const QString evState = ev.value(QStringLiteral("state")).toString();
        QVariantMap updated;
        updateDownloadEntry(key, [&](QVariantMap &m) {
            const QString curState = m.value(QStringLiteral("state")).toString();
            if ((evState.isEmpty() || evState == QLatin1String("active"))
                && (curState == QLatin1String("done") || curState == QLatin1String("failed")
                    || curState == QLatin1String("canceled")))
                return; // a late progress event never revives a finished row
            m.insert(QStringLiteral("received"), qint64(ev.value(QStringLiteral("received")).toDouble()));
            const qint64 total = qint64(ev.value(QStringLiteral("total")).toDouble());
            if (total > 0)
                m.insert(QStringLiteral("total"), total);
            if (ev.contains(QStringLiteral("streams")))
                m.insert(QStringLiteral("streams"), int(ev.value(QStringLiteral("streams")).toDouble()));
            if (ev.contains(QStringLiteral("speed")))
                m.insert(QStringLiteral("speed"), qint64(ev.value(QStringLiteral("speed")).toDouble()));
            if (!evState.isEmpty())
                m.insert(QStringLiteral("state"), evState);
            else if (curState == QLatin1String("paused"))
                return;
            else
                m.insert(QStringLiteral("state"), QStringLiteral("active"));
            updated = m;
        });
        if (!updated.isEmpty())
            persistDownloadEntry(updated, false);
        updateTaskbarProgress();
        scheduleTransferAutoHide();
        emit downloadsChanged();
        return;
    }
    if (kind == QLatin1String("download-stopped")) {
        const bool canceled = ev.value(QStringLiteral("canceled")).toBool();
        QVariantMap updated;
        if (updateDownloadEntry(key, [&](QVariantMap &m) {
                m.insert(QStringLiteral("state"),
                         canceled ? QStringLiteral("canceled") : QStringLiteral("paused"));
                m.insert(QStringLiteral("received"),
                         qint64(ev.value(QStringLiteral("received")).toDouble()));
                const qint64 total = qint64(ev.value(QStringLiteral("total")).toDouble());
                if (total > 0)
                    m.insert(QStringLiteral("total"), total);
                m.insert(QStringLiteral("speed"), qint64(0));
                updated = m;
            }) >= 0)
            persistDownloadEntry(updated, true);
        updateTaskbarProgress();
        scheduleTransferAutoHide();
        emit downloadsChanged();
        return;
    }
    if (kind == QLatin1String("download-starting")) {
        QVariantMap m;
        m.insert(QStringLiteral("key"), key);
        m.insert(QStringLiteral("name"), ev.value(QStringLiteral("suggested")).toString());
        m.insert(QStringLiteral("url"), ev.value(QStringLiteral("uri")).toString());
        m.insert(QStringLiteral("path"), ev.value(QStringLiteral("target")).toString());
        m.insert(QStringLiteral("engine"), ev.value(QStringLiteral("engine")).toString());
        m.insert(QStringLiteral("state"), QStringLiteral("active"));
        m.insert(QStringLiteral("received"), qint64(0));
        m.insert(QStringLiteral("total"), qint64(ev.value(QStringLiteral("size")).toDouble()));
        m.insert(QStringLiteral("streams"), 0);
        m.insert(QStringLiteral("speed"), qint64(0));
        m.insert(QStringLiteral("error"), QString());
        m.insert(QStringLiteral("startedAt"), QDateTime::currentMSecsSinceEpoch());
        const int idx = updateDownloadEntry(key, [&](QVariantMap &existing) { existing = m; });
        if (idx < 0)
            m_downloads.append(m);
        persistDownloadEntry(m, true);
        if (!m_probeMode && !m_isChild)
            showTransferPanel();
        updateTaskbarProgress();
        scheduleTransferAutoHide();
        emit downloadsChanged();
        return;
    }
    if (kind == QLatin1String("done") || kind == QLatin1String("failed")) {
        const bool done = kind == QLatin1String("done");
        const QString path = ev.value(QStringLiteral("path")).toString();
        const qint64 size = qint64(ev.value(QStringLiteral("size")).toDouble());
        const QString error = ev.value(QStringLiteral("error")).toString();
        QVariantMap updated;
        if (updateDownloadEntry(key, [&](QVariantMap &m) {
                m.insert(QStringLiteral("state"),
                         done ? QStringLiteral("done") : QStringLiteral("failed"));
                if (!path.isEmpty())
                    m.insert(QStringLiteral("path"), path);
                m.insert(QStringLiteral("received"), done ? size : m.value(QStringLiteral("received")));
                if (done)
                    m.insert(QStringLiteral("total"), size);
                if (ev.contains(QStringLiteral("sha256")))
                    m.insert(QStringLiteral("sha256"), ev.value(QStringLiteral("sha256")).toString());
                m.insert(QStringLiteral("error"), error);
                m.insert(QStringLiteral("speed"), qint64(0));
                updated = m;
            }) < 0) {
            QVariantMap m;
            m.insert(QStringLiteral("key"), key);
            m.insert(QStringLiteral("name"), QFileInfo(path.isEmpty() ? key : path).fileName());
            m.insert(QStringLiteral("url"), ev.value(QStringLiteral("url")).toString());
            m.insert(QStringLiteral("path"), path.isEmpty() ? key : path);
            m.insert(QStringLiteral("engine"), ev.value(QStringLiteral("via")).toString());
            m.insert(QStringLiteral("state"),
                     done ? QStringLiteral("done") : QStringLiteral("failed"));
            m.insert(QStringLiteral("received"), done ? size : qint64(0));
            m.insert(QStringLiteral("total"), done ? size : qint64(0));
            m.insert(QStringLiteral("error"), error);
            m.insert(QStringLiteral("startedAt"), QDateTime::currentMSecsSinceEpoch());
            m_downloads.append(m);
            updated = m;
        }
        persistDownloadEntry(updated, true);
        updateTaskbarProgress();
        scheduleTransferAutoHide();
        emit downloadsChanged();
        const QString toastPath = path.isEmpty() ? key : path;
        const QString name = QFileInfo(toastPath).fileName();
        if (done) {
            showDownloadToast(name + QStringLiteral(" 下载完成"),
                              QStringLiteral("点击查看下载列表"), false, toastPath);
        } else {
            showDownloadToast(name + QStringLiteral(" 下载失败"),
                              error.isEmpty() ? QStringLiteral("下载失败") : error, true, toastPath);
        }
    }
}

void ShellController::startSegmentedJob(const QJsonObject &job)
{
    if (!g_downloadManager)
        return;
    tb::DownloadRequest req;
    req.key = job.value(QStringLiteral("key")).toString();
    req.url = QUrl(job.value(QStringLiteral("url")).toString());
    req.targetPath = job.value(QStringLiteral("target")).toString();
    if (req.targetPath.isEmpty())
        req.targetPath = req.key;
    if (req.key.isEmpty())
        req.key = req.targetPath;
    req.cookieHeader = job.value(QStringLiteral("cookie")).toString();
    req.referer = job.value(QStringLiteral("referer")).toString();
    req.userAgent = job.value(QStringLiteral("userAgent")).toString();
    req.proxy = m_activeProxy.proxyForUrl(req.url);
    g_downloadManager->enqueue(req, m_downloadStreams);
}

void ShellController::loadStoredDownloads()
{
    if (!g_store || !g_store->isOpen())
        return;
    const QVector<QVariantMap> rows = g_store->downloads();
    for (const QVariantMap &row : rows) {
        const QString key = row.value(QStringLiteral("targetPath")).toString();
        if (key.isEmpty() || !downloadEntry(key).isEmpty())
            continue;
        QVariantMap m = row;
        m.insert(QStringLiteral("key"), key);
        m.insert(QStringLiteral("name"), QFileInfo(key).fileName());
        m.insert(QStringLiteral("path"), key);
        m.insert(QStringLiteral("startedAt"), row.value(QStringLiteral("createdAt")).toLongLong());
        const QString state = row.value(QStringLiteral("state")).toString();
        if (state == QLatin1String("active") || state == QLatin1String("probing")
            || state == QLatin1String("queued")) {
            m.insert(QStringLiteral("state"), QStringLiteral("paused"));
            g_store->recordDownload(row.value(QStringLiteral("url")).toString(), key,
                                    row.value(QStringLiteral("total")).toLongLong(),
                                    row.value(QStringLiteral("received")).toLongLong(),
                                    QStringLiteral("paused"),
                                    row.value(QStringLiteral("engine")).toString(), QString(), 0);
        }
        m.insert(QStringLiteral("speed"), qint64(0));
        m_downloads.append(m);
    }
    if (!rows.isEmpty()) {
        updateTaskbarProgress();
        emit downloadsChanged();
    }
}

void ShellController::applyDownloadSettingsToEngines()
{
    for (const QPointer<ShellController> &w : g_windows) {
        if (!w)
            continue;
        for (const Tab &t : w->m_tabs) {
            if (t.engine)
                t.engine->setDownloadConfig(m_downloadSegmented, m_downloadStreams);
        }
    }
}

void ShellController::removeDownloadParts(const QString &targetPath)
{
    const QFileInfo fi(targetPath);
    const QString dir = fi.absolutePath();
    const QString name = fi.fileName();
    QDir d(dir);
    const QStringList entries = d.entryList(QDir::Files);
    for (const QString &entry : entries) {
        if (entry == name + QStringLiteral(".part")
            || entry == name + QStringLiteral(".part.json")
            || entry == name + QStringLiteral(".part.lock")
            || (entry.startsWith(name + QLatin1Char('.')) && entry.endsWith(QStringLiteral(".part")))) {
            QFile::remove(d.filePath(entry));
        }
    }
}

void ShellController::openDownloadFolder(const QString &path)
{
    QString target = path.trimmed();
    if (target.isEmpty())
        target = m_downloadDir;
    const QFileInfo fi(target);
    if (fi.exists() && fi.isFile()) {
        QProcess::startDetached(QStringLiteral("explorer.exe"),
                                {QStringLiteral("/select,"), QDir::toNativeSeparators(fi.absoluteFilePath())});
        return;
    }
    QString dir = target;
    if (fi.exists() && fi.isDir())
        dir = fi.absoluteFilePath();
    else
        dir = QFileInfo(target).absolutePath();
    QDir().mkpath(dir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}

void ShellController::openDownloadFile(const QString &path)
{
    if (path.trimmed().isEmpty())
        return;
    if (QFileInfo::exists(path)) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
        return;
    }
    openDownloadFolder(path);
}

// Starts an outbound OLE file drag for a completed download. Blocks in
// DoDragDrop (nested message loop) until the user drops or cancels; QML only
// calls this once the pointer crossed the drag threshold with the button down.
bool ShellController::beginDownloadDrag(const QString &key)
{
    if (m_fileDragActive || key.isEmpty())
        return false;
    const QVariantMap entry = downloadEntry(key);
    if (entry.isEmpty())
        return false;
    if (entry.value(QStringLiteral("state")).toString() != QLatin1String("done")) {
        showStatus(QStringLiteral("下载完成后才能拖出文件"));
        return false;
    }
    QString path = entry.value(QStringLiteral("path")).toString();
    if (path.isEmpty())
        path = entry.value(QStringLiteral("key")).toString();
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile()) {
        showStatus(QStringLiteral("文件已不存在或被移动"));
        return false;
    }
    if (m_transferHideTimer)
        m_transferHideTimer->stop();
    m_fileDragActive = true;
    const bool accepted = tb::startFileDrag(QStringList{info.absoluteFilePath()});
    m_fileDragActive = false;
    scheduleTransferAutoHide();
    return accepted;
}

void ShellController::removeDownloadRecord(const QString &key)
{
    if (key.isEmpty())
        return;
    for (int i = 0; i < m_downloads.size(); ++i) {
        if (m_downloads[i].value(QStringLiteral("key")).toString() != key)
            continue;
        const QString state = m_downloads[i].value(QStringLiteral("state")).toString();
        if (state == QLatin1String("active") || state == QLatin1String("queued"))
            return;
        m_downloads.removeAt(i);
        break;
    }
    if (m_store)
        m_store->removeDownloadRecord(key);
    emit downloadsChanged();
}

void ShellController::clearFinishedDownloads()
{
    QVector<QVariantMap> kept;
    for (const QVariantMap &m : m_downloads) {
        const QString state = m.value(QStringLiteral("state")).toString();
        if (state == QLatin1String("active") || state == QLatin1String("queued")
            || state == QLatin1String("paused"))
            kept.append(m);
    }
    m_downloads = kept;
    if (g_store && g_store->isOpen())
        g_store->clearDownloads();
    emit downloadsChanged();
}

void ShellController::pauseDownload(const QString &key)
{
    if (g_downloadManager)
        g_downloadManager->pause(key);
}

void ShellController::moveDownload(const QString &key, int delta)
{
    if (g_downloadManager && g_downloadManager->moveQueued(key, delta))
        emit downloadsChanged();
}

void ShellController::pinDownload(const QString &key)
{
    if (g_downloadManager && g_downloadManager->pinQueued(key))
        emit downloadsChanged();
}

void ShellController::resumeDownload(const QString &key)
{
    if (!g_downloadManager)
        return;
    const QString state = g_downloadManager->stateOf(key);
    if (!state.isEmpty()) {
        if (state == QLatin1String("paused"))
            g_downloadManager->resume(key);
        else if (state == QLatin1String("failed") || state == QLatin1String("canceled"))
            g_downloadManager->retry(key);
        return;
    }
    // A paused row restored from the downloads table (no in-memory task):
    // enqueue it fresh; the engine adopts the leftover part when it matches.
    const QVariantMap entry = downloadEntry(key);
    const QUrl url(entry.value(QStringLiteral("url")).toString());
    if (url.isEmpty())
        return;
    tb::DownloadRequest req;
    req.key = key;
    req.url = url;
    req.targetPath = key;
    req.proxy = m_activeProxy.proxyForUrl(url);
    g_downloadManager->enqueue(req, m_downloadStreams);
    QVariantMap updated;
    updateDownloadEntry(key, [&](QVariantMap &m) {
        m.insert(QStringLiteral("state"), QStringLiteral("queued"));
        m.insert(QStringLiteral("error"), QString());
        updated = m;
    });
    if (!updated.isEmpty())
        persistDownloadEntry(updated, true);
    emit downloadsChanged();
}

void ShellController::cancelDownload(const QString &key)
{
    if (!g_downloadManager)
        return;
    if (!g_downloadManager->stateOf(key).isEmpty()) {
        g_downloadManager->cancel(key);
        return;
    }
    removeDownloadParts(key);
    QVariantMap updated;
    if (updateDownloadEntry(key, [&](QVariantMap &m) {
            m.insert(QStringLiteral("state"), QStringLiteral("canceled"));
            m.insert(QStringLiteral("speed"), qint64(0));
            updated = m;
        }) >= 0) {
        persistDownloadEntry(updated, true);
        emit downloadsChanged();
    }
}

void ShellController::retryDownload(const QString &key)
{
    if (!g_downloadManager)
        return;
    const QString state = g_downloadManager->stateOf(key);
    if (!state.isEmpty()) {
        g_downloadManager->retry(key);
        return;
    }
    const QVariantMap entry = downloadEntry(key);
    const QUrl url(entry.value(QStringLiteral("url")).toString());
    if (url.isEmpty())
        return;
    tb::DownloadRequest req;
    req.key = key;
    req.url = url;
    req.targetPath = key;
    req.proxy = m_activeProxy.proxyForUrl(url);
    g_downloadManager->enqueue(req, m_downloadStreams);
    QVariantMap updated;
    updateDownloadEntry(key, [&](QVariantMap &m) {
        m.insert(QStringLiteral("state"), QStringLiteral("queued"));
        m.insert(QStringLiteral("error"), QString());
        updated = m;
    });
    if (!updated.isEmpty())
        persistDownloadEntry(updated, true);
    emit downloadsChanged();
}

void ShellController::openConfigDir()
{
    QDir().mkpath(m_options.configDir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_options.configDir));
}

void ShellController::openDownloadDir()
{
    QDir().mkpath(m_downloadDir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_downloadDir));
}

// ---------------------------------------------------------------------------
// Routing, proxy & local static server (M3)
// ---------------------------------------------------------------------------

QString ShellController::routingFilePath() const
{
    return QDir(m_options.configDir).filePath(QStringLiteral("routing.json"));
}

QVariantList ShellController::routingRules() const
{
    return routingRulesList();
}

QVariantList ShellController::routingRulesList() const
{
    QVariantList out;
    if (!g_routeRules)
        return out;
    for (const tb::RouteRule &r : g_routeRules->rules()) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), r.id);
        m.insert(QStringLiteral("enabled"), r.enabled);
        m.insert(QStringLiteral("match"), tb::RouteRules::matchTypeName(r.match));
        m.insert(QStringLiteral("matchLabel"), tb::RouteRules::matchTypeLabel(r.match));
        m.insert(QStringLiteral("pattern"), r.pattern);
        m.insert(QStringLiteral("scope"), tb::RouteRules::scopeName(r.scope));
        m.insert(QStringLiteral("scopeLabel"),
                 r.scope == tb::RouteScope::Document ? QStringLiteral("主文档")
                 : r.scope == tb::RouteScope::Subresource ? QStringLiteral("子资源")
                 : QStringLiteral("全部"));
        m.insert(QStringLiteral("action"), tb::RouteRules::actionName(r.action));
        m.insert(QStringLiteral("actionLabel"), tb::RouteRules::actionLabel(r.action));
        m.insert(QStringLiteral("target"), r.target);
        m.insert(QStringLiteral("fallback"), r.fallback);
        m.insert(QStringLiteral("summary"),
                 QStringLiteral("%1: %2")
                     .arg(tb::RouteRules::matchTypeName(r.match), r.pattern));
        out.append(m);
    }
    return out;
}

QVariantList ShellController::routeHits() const
{
    QVariantList out;
    for (int i = g_routeHits.size() - 1; i >= 0 && out.size() < 100; --i) {
        const QJsonObject &h = g_routeHits.at(i);
        QVariantMap m;
        const qint64 ts = qint64(h.value(QStringLiteral("time")).toDouble());
        m.insert(QStringLiteral("time"),
                 QDateTime::fromMSecsSinceEpoch(ts).toString(QStringLiteral("HH:mm:ss")));
        m.insert(QStringLiteral("host"), h.value(QStringLiteral("host")).toString());
        m.insert(QStringLiteral("url"), h.value(QStringLiteral("url")).toString());
        m.insert(QStringLiteral("ruleId"), h.value(QStringLiteral("ruleId")).toString());
        const QString action = h.value(QStringLiteral("action")).toString();
        m.insert(QStringLiteral("action"), action);
        tb::RouteAction parsed = tb::RouteAction::Block;
        tb::RouteRules::parseAction(action, &parsed);
        m.insert(QStringLiteral("actionLabel"), tb::RouteRules::actionLabel(parsed));
        out.append(m);
    }
    return out;
}

void ShellController::onRouteHit(const QJsonObject &hit)
{
    g_routeHits.append(hit);
    while (g_routeHits.size() > 200)
        g_routeHits.removeFirst();
    for (const QPointer<ShellController> &w : g_windows) {
        if (w)
            emit w->routeHitsChanged();
    }
}

void ShellController::syncRoutesToEngines()
{
    if (!g_routeRules)
        return;
    for (const QPointer<ShellController> &w : g_windows) {
        if (!w)
            continue;
        for (const Tab &t : w->m_tabs) {
            if (t.engine)
                t.engine->setRouteConfig(*g_routeRules);
        }
    }
}

void ShellController::persistRoutes()
{
    if (!g_routeRules)
        return;
    QString error;
    if (!g_routeRules->save(routingFilePath(), &error))
        showStatus(QStringLiteral("保存路由规则失败：%1").arg(error));
}

void ShellController::setupRouteWatcher(bool reattach)
{
    const QString path = routingFilePath();
    const QString dir = m_options.configDir;
    if (!m_routeWatcher) {
        m_routeWatcher = new QFileSystemWatcher(this);
        m_routeReloadTimer = new QTimer(this);
        m_routeReloadTimer->setSingleShot(true);
        m_routeReloadTimer->setInterval(150);
        connect(m_routeReloadTimer, &QTimer::timeout, this, [this]() {
            reloadRoutesFromDisk();
            setupRouteWatcher(true);
        });
        const auto schedule = [this]() { m_routeReloadTimer->start(); };
        connect(m_routeWatcher, &QFileSystemWatcher::fileChanged, this, schedule);
        connect(m_routeWatcher, &QFileSystemWatcher::directoryChanged, this, schedule);
    }
    if (reattach) {
        // Windows drops a file watch when the file is replaced atomically.
        if (!m_routeWatcher->files().isEmpty())
            m_routeWatcher->removePaths(m_routeWatcher->files());
        if (!m_routeWatcher->directories().isEmpty())
            m_routeWatcher->removePaths(m_routeWatcher->directories());
    }
    if (QDir().exists(dir) && !m_routeWatcher->directories().contains(dir))
        m_routeWatcher->addPath(dir);
    if (QFileInfo::exists(path) && !m_routeWatcher->files().contains(path))
        m_routeWatcher->addPath(path);
}

void ShellController::reloadRoutesFromDisk()
{
    if (!g_routeRules)
        return;
    const QString path = routingFilePath();
    QFile file(path);
    if (!file.exists())
        return; // transient during atomic replace; keep the current rules
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QByteArray incoming = file.readAll();
    tb::RouteRules fresh;
    QString error;
    if (!fresh.loadFromJson(incoming, &error)) {
        showStatus(QStringLiteral("routing.json 无法解析，保留当前规则：%1").arg(error));
        return;
    }
    if (fresh.toJson() == g_routeRules->toJson()) {
        if (m_routingEnabled != g_routeRules->enabled())
            g_routeRules->setEnabled(m_routingEnabled);
        return;
    }
    fresh.setEnabled(m_routingEnabled);
    g_routeRules->setRules(fresh.rules());
    syncRoutesToEngines();
    for (const QPointer<ShellController> &w : g_windows) {
        if (w) {
            emit w->routingChanged();
            w->showStatus(QStringLiteral("路由规则已从 routing.json 重新加载"));
        }
    }
}

void ShellController::setRoutingEnabled(bool on)
{
    m_routingEnabled = on;
    saveSetting(QStringLiteral("routing.enabled"), on);
    if (g_routeRules)
        g_routeRules->setEnabled(on);
    syncRoutesToEngines();
    emit routingChanged();
}

void ShellController::setRuleEnabled(const QString &id, bool on)
{
    if (!g_routeRules)
        return;
    QList<tb::RouteRule> rules = g_routeRules->rules();
    bool changed = false;
    for (tb::RouteRule &r : rules) {
        if (r.id == id) {
            r.enabled = on;
            changed = true;
        }
    }
    if (!changed)
        return;
    g_routeRules->setRules(rules);
    persistRoutes();
    syncRoutesToEngines();
    emit routingChanged();
}

QVariantMap ShellController::saveRule(const QVariantMap &rule)
{
    QVariantMap out;
    auto fail = [&](const QString &message) {
        out.insert(QStringLiteral("ok"), false);
        out.insert(QStringLiteral("error"), message);
        return out;
    };
    if (!g_routeRules)
        return fail(QStringLiteral("路由规则尚未初始化"));
    tb::RouteRule r;
    r.id = rule.value(QStringLiteral("id")).toString().trimmed();
    r.enabled = rule.value(QStringLiteral("enabled"), true).toBool();
    if (!tb::RouteRules::parseMatchType(rule.value(QStringLiteral("match")).toString(), &r.match))
        return fail(QStringLiteral("匹配类型无效"));
    r.pattern = rule.value(QStringLiteral("pattern")).toString().trimmed();
    if (!tb::RouteRules::parseScope(rule.value(QStringLiteral("scope")).toString(), &r.scope))
        return fail(QStringLiteral("作用域无效"));
    if (!tb::RouteRules::parseAction(rule.value(QStringLiteral("action")).toString(), &r.action))
        return fail(QStringLiteral("动作无效"));
    r.target = rule.value(QStringLiteral("target")).toString().trimmed();
    r.fallback = rule.value(QStringLiteral("fallback")).toString().trimmed();
    if (r.fallback.isEmpty())
        r.fallback = QStringLiteral("index.html");
    QString error;
    if (!tb::RouteRules::validateRule(r, &error, true))
        return fail(error);
    if (r.action == tb::RouteAction::LocalSite || r.action == tb::RouteAction::LocalPage)
        r.target = QDir::cleanPath(r.target);
    if (r.id.isEmpty())
        r.id = tb::RouteRules::newRuleId();
    QList<tb::RouteRule> rules = g_routeRules->rules();
    bool replaced = false;
    for (int i = 0; i < rules.size(); ++i) {
        if (rules[i].id == r.id) {
            rules[i] = r;
            replaced = true;
            break;
        }
    }
    if (!replaced)
        rules.append(r);
    g_routeRules->setRules(rules);
    persistRoutes();
    syncRoutesToEngines();
    emit routingChanged();
    out.insert(QStringLiteral("ok"), true);
    out.insert(QStringLiteral("id"), r.id);
    return out;
}

void ShellController::removeRule(const QString &id)
{
    if (!g_routeRules)
        return;
    QList<tb::RouteRule> rules = g_routeRules->rules();
    const int before = rules.size();
    for (int i = rules.size() - 1; i >= 0; --i) {
        if (rules[i].id == id)
            rules.removeAt(i);
    }
    if (rules.size() == before)
        return;
    g_routeRules->setRules(rules);
    persistRoutes();
    syncRoutesToEngines();
    emit routingChanged();
}

void ShellController::moveRule(const QString &id, int delta)
{
    if (!g_routeRules)
        return;
    QList<tb::RouteRule> rules = g_routeRules->rules();
    int index = -1;
    for (int i = 0; i < rules.size(); ++i) {
        if (rules[i].id == id) {
            index = i;
            break;
        }
    }
    if (index < 0)
        return;
    const int target = index + delta;
    if (target < 0 || target >= rules.size())
        return;
    rules.swapItemsAt(index, target);
    g_routeRules->setRules(rules);
    persistRoutes();
    syncRoutesToEngines();
    emit routingChanged();
}

void ShellController::testRoute(const QString &url)
{
    QString input = url.trimmed();
    QVariantMap res;
    if (input.isEmpty()) {
        m_routeTestResult = res;
        emit routeTestChanged();
        return;
    }
    if (!input.contains(QLatin1String("://")))
        input = QStringLiteral("https://") + input;
    res.insert(QStringLiteral("url"), input);
    if (!g_routeRules) {
        res.insert(QStringLiteral("matched"), false);
        res.insert(QStringLiteral("enabled"), false);
    } else {
        const tb::RouteTestResult r = g_routeRules->test(input, true);
        res.insert(QStringLiteral("matched"), r.matched);
        res.insert(QStringLiteral("enabled"), r.enabled);
        res.insert(QStringLiteral("ruleId"), r.ruleId);
        res.insert(QStringLiteral("match"), tb::RouteRules::matchTypeName(r.match));
        res.insert(QStringLiteral("matchLabel"), tb::RouteRules::matchTypeLabel(r.match));
        res.insert(QStringLiteral("pattern"), r.pattern);
        res.insert(QStringLiteral("scope"), tb::RouteRules::scopeName(r.scope));
        res.insert(QStringLiteral("action"), tb::RouteRules::actionName(r.action));
        res.insert(QStringLiteral("actionLabel"), tb::RouteRules::actionLabel(r.action));
        res.insert(QStringLiteral("target"), r.target);
        res.insert(QStringLiteral("fallback"), r.fallback);
    }
    m_routeTestResult = res;
    emit routeTestChanged();
}

void ShellController::clearRouteHits()
{
    g_routeHits.clear();
    for (const QPointer<ShellController> &w : g_windows) {
        if (w)
            emit w->routeHitsChanged();
    }
}

QVariantMap ShellController::saveProxySettings(const QString &mode, const QString &host, int port,
                                              const QString &bypass)
{
    QVariantMap out;
    tb::ProxySettings p;
    p.mode = mode.trimmed().toLower();
    p.host = host.trimmed();
    p.port = port;
    p.bypass = bypass.trimmed();
    QString error;
    if (!p.isValid(&error)) {
        out.insert(QStringLiteral("ok"), false);
        out.insert(QStringLiteral("error"), error);
        return out;
    }
    if (p.bypass.isEmpty())
        p.bypass = QStringLiteral("localhost,127.0.0.1");
    p.save(*m_settings);
    m_proxy = p;
    m_proxyRestartPending = (p != m_activeProxy);
    emit proxyChanged();
    out.insert(QStringLiteral("ok"), true);
    out.insert(QStringLiteral("restart"), m_proxyRestartPending);
    return out;
}

void ShellController::switchToDirectProxy()
{
    tb::ProxySettings p = m_proxy;
    p.mode = QStringLiteral("direct");
    p.save(*m_settings);
    m_proxy = p;
    m_proxyRestartPending = (p != m_activeProxy);
    emit proxyChanged();
    showStatus(QStringLiteral("已切换为直连；重启 Breezer 后生效"));
}

QString ShellController::localFilePath(const QString &url) const
{
    return m_localServer ? m_localServer->localFilePathForUrl(url) : QString();
}

void ShellController::pickPathAsync(bool directory, const QString &initial)
{
    openPicker(directory ? QStringLiteral("folder") : QStringLiteral("open"),
               directory ? QStringLiteral("选择目录") : QStringLiteral("选择文件"),
               directory ? QString() : QStringLiteral("*.html;*.htm;*.mht;*.*"),
               initial, QString(), QString(), QStringLiteral("pickPath"));
}

void ShellController::pickerConfirm(const QString &path)
{
    if (!m_saveDialogVisible)
        return;
    if (m_saveDialogMode == QLatin1String("save"))
        return; // save mode uses saveDialogConfirm (filename + suffix) instead.
    acceptPickerPath(path);
}

void ShellController::acceptPickerPath(const QString &path)
{
    const QString mode = m_saveDialogMode;
    const QString purpose = m_pickerPurpose;
    const QString dir = m_saveDialogDir;
    if (mode == QLatin1String("folder")) {
        QString chosen = path.trimmed();
        if (chosen.isEmpty())
            chosen = dir;
        chosen = QDir::cleanPath(chosen);
        // A path returned by an external picker is untrusted input: verify it
        // still exists as a directory before handing it to the caller.
        if (chosen.isEmpty() || !QFileInfo(chosen).isDir()) {
            showStatus(QStringLiteral("请选择有效的文件夹"));
            return;
        }
        m_saveDialogVisible = false;
        m_pickerPending = false;
        emit saveDialogChanged();
        if (purpose == QLatin1String("pickPath"))
            emit pathPicked(chosen, true);
        return;
    }
    QString filePath = path.trimmed();
    if (filePath.isEmpty() && mode == QLatin1String("open")) {
        showStatus(QStringLiteral("请选择要打开的文件"));
        return;
    }
    if (mode == QLatin1String("open")) {
        const QFileInfo fi(filePath);
        if (!fi.exists() || fi.isDir()) {
            showStatus(QStringLiteral("请选择有效的文件"));
            return;
        }
        filePath = QDir::cleanPath(fi.absoluteFilePath());
    }
    m_saveDialogVisible = false;
    m_pickerPending = false;
    m_pickerMulti = false;
    emit saveDialogChanged();
    if (mode == QLatin1String("save"))
        return;
    if (purpose == QLatin1String("webFile")) {
        m_pickerPurpose.clear();
        deliverWebFiles(QStringList{filePath});
        QTimer::singleShot(0, this, [this]() { processNextWebFileRequest(); });
        return;
    }
    if (purpose == QLatin1String("importPasswords"))
        importPasswordsPath(filePath);
    else if (purpose == QLatin1String("importCookies"))
        importCookiesPath(filePath);
    else if (purpose == QLatin1String("openLocal"))
        openLocalPath(filePath);
    else if (purpose == QLatin1String("pickPath"))
        emit pathPicked(filePath, false);
}

void ShellController::pickerCancel()
{
    closeSaveDialog();
}

void ShellController::openLocalFile()
{
    openPicker(QStringLiteral("open"), QStringLiteral("打开本地文件"),
               QStringLiteral("*.html;*.htm;*.mht;*.*"), QString(), QString(), QString(),
               QStringLiteral("openLocal"));
}

QString ShellController::ensureLocalServerUrl(const QString &path)
{
    if (!m_localServer)
        m_localServer = new LocalStaticServer(this);
    QString error;
    if (!m_localServer->start(&error)) {
        showStatus(QStringLiteral("本地静态服务启动失败：%1").arg(error));
        return QString();
    }
    QString absPath;
    const QString url = m_localServer->urlForLocalPath(path, &absPath);
    if (url.isEmpty())
        showStatus(QStringLiteral("无法打开本地路径：%1").arg(path));
    return url;
}

void ShellController::openLocalPath(const QString &path)
{
    if (path.isEmpty())
        return;
    const QString url = ensureLocalServerUrl(path);
    // Opening a local file (Explorer file association forwarded from another
    // instance, or Ctrl+O) must never replace the page the user is on: add a
    // tab and switch to it.
    if (!url.isEmpty())
        newTab(url);
}

QString ShellController::resolveLocalUrl(const QString &url, QString *localPath)
{
    const QUrl u(url);
    if (u.scheme().compare(QLatin1String("file"), Qt::CaseInsensitive) != 0)
        return url;
    const QString filePath = u.toLocalFile();
    if (filePath.isEmpty() || !QFileInfo::exists(filePath))
        return url;
    if (!m_localServer)
        m_localServer = new LocalStaticServer(this);
    QString error;
    if (!m_localServer->start(&error))
        return url;
    QString absPath;
    const QString served = m_localServer->urlForLocalPath(filePath, &absPath);
    if (served.isEmpty())
        return url;
    if (localPath)
        *localPath = absPath;
    return served;
}

// ---------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------

void ShellController::loadSettings()
{
    if (!m_settings)
        return;
    m_themeMode = m_settings->value(QStringLiteral("theme.mode"), QStringLiteral("system")).toString();
    if (m_themeMode != QLatin1String("system") && m_themeMode != QLatin1String("light")
        && m_themeMode != QLatin1String("dark"))
        m_themeMode = QStringLiteral("system");
    m_reducedMotion = m_settings->value(QStringLiteral("motion.reduced"), false).toBool();
    m_showBookmarksBar = m_settings->value(QStringLiteral("browser.bookmarksBar"), true).toBool();
    m_devToolsEnabled = m_settings->value(QStringLiteral("browser.devTools"), true).toBool();
    m_restoreSession = m_settings->value(QStringLiteral("browser.restoreSession"), true).toBool();
    m_takeoverHtml = m_settings->value(QStringLiteral("assoc.takeoverHtml"), false).toBool();
    m_confirmCloseWithDownloads =
        m_settings->value(QStringLiteral("browser.confirmCloseWithDownloads"), false).toBool();
    m_passwordAutofill = m_settings->value(QStringLiteral("browser.passwordAutofill"), true).toBool();
    m_searchEngine = m_settings->value(QStringLiteral("browser.searchEngine"), QStringLiteral("bing")).toString();
    if (!isValidSearchEngine(m_searchEngine))
        m_searchEngine = QStringLiteral("bing");
    m_searchSuggestions =
        m_settings->value(QStringLiteral("browser.searchSuggestions"), true).toBool();
    m_accent = m_settings->value(QStringLiteral("accent"), QStringLiteral("cobalt")).toString();
    if (!isValidAccent(m_accent))
        m_accent = QStringLiteral("cobalt");
    m_historyMaxItems = qBound(100, m_settings->value(QStringLiteral("history.maxItems"), 5000).toInt(), 100000);
    m_downloadDir = m_settings->value(QStringLiteral("browser.downloadDir"), defaultDownloadDir()).toString();
    if (m_downloadDir.isEmpty())
        m_downloadDir = defaultDownloadDir();
    m_downloadDir = QDir::cleanPath(m_downloadDir);
    m_downloadStreams = qBound(1, m_settings->value(QStringLiteral("browser.downloadStreams"), 4).toInt(), 16);
    m_downloadConcurrency = qBound(1, m_settings->value(QStringLiteral("browser.downloadConcurrency"), 3).toInt(), 8);
    m_downloadSegmented = m_settings->value(QStringLiteral("browser.downloadSegmented"), true).toBool();
    m_routingEnabled = m_settings->value(QStringLiteral("routing.enabled"), true).toBool();
    m_proxy = tb::ProxySettings::load(*m_settings);
}

void ShellController::saveSetting(const QString &key, const QVariant &value)
{
    if (!m_settings)
        return;
    m_settings->setValue(key, value);
    m_settings->sync();
}

bool ShellController::darkTheme() const
{
    if (m_themeMode == QLatin1String("dark"))
        return true;
    if (m_themeMode == QLatin1String("light"))
        return false;
    return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
}

QString ShellController::themeMode() const
{
    return m_themeMode;
}

bool ShellController::reducedMotion() const
{
    return m_reducedMotion;
}

bool ShellController::showBookmarksBar() const
{
    return m_showBookmarksBar;
}

bool ShellController::devToolsEnabled() const
{
    return m_devToolsEnabled;
}

bool ShellController::restoreSession() const
{
    return m_restoreSession;
}

QString ShellController::downloadDir() const
{
    return m_downloadDir;
}

QString ShellController::appVersion() const
{
    return QCoreApplication::applicationVersion();
}

QString ShellController::webView2Version() const
{
    return m_webView2Version;
}

void ShellController::setThemeMode(const QString &mode)
{
    if (mode != QLatin1String("system") && mode != QLatin1String("light")
        && mode != QLatin1String("dark"))
        return;
    if (m_themeMode == mode)
        return;
    m_themeMode = mode;
    saveSetting(QStringLiteral("theme.mode"), mode);
    applyEngineBackgroundColor();
    emit settingsChanged();
}

void ShellController::setAccent(const QString &name)
{
    if (!isValidAccent(name) || m_accent == name)
        return;
    m_accent = name;
    saveSetting(QStringLiteral("accent"), name);
    emit settingsChanged();
}

void ShellController::setSearchEngine(const QString &name)
{
    if (!isValidSearchEngine(name) || m_searchEngine == name)
        return;
    m_searchEngine = name;
    saveSetting(QStringLiteral("browser.searchEngine"), name);
    if (m_suggestProvider)
        m_suggestProvider->cancel();
    emit settingsChanged();
}

void ShellController::setSearchSuggestions(bool on)
{
    if (m_searchSuggestions == on)
        return;
    m_searchSuggestions = on;
    saveSetting(QStringLiteral("browser.searchSuggestions"), on);
    if (m_suggestProvider) {
        m_suggestProvider->setEnabled(on);
        if (!on)
            m_suggestProvider->cancel();
    }
    emit settingsChanged();
}

void ShellController::setReducedMotion(bool on)
{
    if (m_reducedMotion == on)
        return;
    m_reducedMotion = on;
    saveSetting(QStringLiteral("motion.reduced"), on);
    emit settingsChanged();
}

void ShellController::setShowBookmarksBar(bool on)
{
    if (m_showBookmarksBar == on)
        return;
    m_showBookmarksBar = on;
    saveSetting(QStringLiteral("browser.bookmarksBar"), on);
    emit settingsChanged();
    emit bookmarksChanged();
}

void ShellController::setDevToolsEnabled(bool on)
{
    if (m_devToolsEnabled == on)
        return;
    m_devToolsEnabled = on;
    saveSetting(QStringLiteral("browser.devTools"), on);
    emit settingsChanged();
}

void ShellController::setRestoreSession(bool on)
{
    if (m_restoreSession == on)
        return;
    m_restoreSession = on;
    saveSetting(QStringLiteral("browser.restoreSession"), on);
    emit settingsChanged();
}

void ShellController::setDownloadStreams(int n)
{
    n = qBound(1, n, 16);
    if (m_downloadStreams == n)
        return;
    m_downloadStreams = n;
    saveSetting(QStringLiteral("browser.downloadStreams"), n);
    if (g_downloadManager)
        g_downloadManager->setDefaultStreams(n);
    applyDownloadSettingsToEngines();
    emit settingsChanged();
}

void ShellController::setDownloadConcurrency(int n)
{
    n = qBound(1, n, 8);
    if (m_downloadConcurrency == n)
        return;
    m_downloadConcurrency = n;
    saveSetting(QStringLiteral("browser.downloadConcurrency"), n);
    if (g_downloadManager)
        g_downloadManager->setConcurrency(n);
    emit settingsChanged();
}

void ShellController::setDownloadSegmented(bool on)
{
    if (m_downloadSegmented == on)
        return;
    m_downloadSegmented = on;
    saveSetting(QStringLiteral("browser.downloadSegmented"), on);
    applyDownloadSettingsToEngines();
    emit settingsChanged();
}

// ---------------------------------------------------------------------------
// M6: default browser / single instance / close confirmation
// ---------------------------------------------------------------------------

QWindow *ShellController::mainWindow() const
{
    return m_window;
}

void ShellController::refreshDefaultBrowser()
{
    tb::DefaultBrowser db;
    const tb::DefaultBrowserProbe pr =
        db.probe(tb::DefaultBrowser::exePath(), m_takeoverHtml);
    m_defaultBrowser = pr.isDefault();
    m_pdfDefault = pr.pdfDefault;
    emit defaultBrowserChanged();
}

void ShellController::openDefaultAppsSettings()
{
    if (tb::DefaultBrowser::openDefaultAppsSettings())
        showStatus(QStringLiteral("已打开 Windows 默认应用设置：找到 Breezer 并设为默认"));
    else
        showStatus(QStringLiteral("无法打开 Windows 默认应用设置"));
    refreshDefaultBrowser();
}

void ShellController::openPdfDefaultSettings()
{
    if (tb::DefaultBrowser::openDefaultAppsSettings())
        showStatus(QStringLiteral("已打开 Windows 默认应用设置：把 .pdf 的默认程序设为 Breezer"));
    else
        showStatus(QStringLiteral("无法打开 Windows 默认应用设置"));
    refreshDefaultBrowser();
}

void ShellController::setTakeoverHtml(bool on)
{
    if (m_takeoverHtml == on)
        return;
    m_takeoverHtml = on;
    saveSetting(QStringLiteral("assoc.takeoverHtml"), on);
    tb::DefaultBrowser db;
    QString err;
    if (!db.setTakeoverHtml(on, tb::DefaultBrowser::exePath(), &err))
        showStatus(QStringLiteral("更新 HTML 关联失败：") + err);
    emit settingsChanged();
}

void ShellController::setConfirmCloseWithDownloads(bool on)
{
    if (m_confirmCloseWithDownloads == on)
        return;
    m_confirmCloseWithDownloads = on;
    saveSetting(QStringLiteral("browser.confirmCloseWithDownloads"), on);
    emit settingsChanged();
}

void ShellController::setHistoryMaxItems(int n)
{
    n = qBound(100, n, 100000);
    if (m_historyMaxItems == n)
        return;
    m_historyMaxItems = n;
    saveSetting(QStringLiteral("history.maxItems"), n);
    if (m_store && m_store->isOpen()) {
        m_store->trimHistory(n);
        emit historyStoreChanged();
    }
    emit settingsChanged();
}

bool ShellController::hasActiveDownloads() const
{
    for (const QVariantMap &m : m_downloads) {
        const QString st = m.value(QStringLiteral("state")).toString();
        if (st == QLatin1String("active") || st == QLatin1String("queued")
            || st == QLatin1String("probing"))
            return true;
    }
    return false;
}

void ShellController::pauseDownloadsForExit()
{
    if (!g_downloadManager)
        return;
    int otherWindows = 0;
    for (const QPointer<ShellController> &w : g_windows) {
        if (w && w != this)
            ++otherWindows;
    }
    if (otherWindows > 0)
        return;
    g_downloadManager->pauseAll();
    // Give aborted replies a chance to deliver finishStop (persists the .part
    // sidecar and emits download-stopped so browser.db records "paused").
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 500) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        if (!g_downloadManager->hasActive())
            break;
        QThread::msleep(10);
    }
}

void ShellController::requestCloseWithAnimation()
{
    if (!m_window || m_closing)
        return;
    if (!windowAnimationsEnabled() || m_reducedMotion || m_options.quitAfterMs > 0) {
        finishClose();
        return;
    }
    if (m_closeAnimating)
        return;
    m_closeAnimating = true;
    emit windowCloseRequested();
    // Safety net: if QML never completes the fade, still close.
    QPointer<ShellController> self(this);
    QTimer::singleShot(600, this, [self]() {
        if (self && self->m_closeAnimating)
            self->finishClose();
    });
}

void ShellController::finishClose()
{
    if (!m_window || m_closing)
        return;
    m_closeAnimating = false;
    m_closeConfirmed = true;
    if (m_confirmCloseWithDownloads || hasActiveDownloads())
        pauseDownloadsForExit();
    m_window->close();
}

void ShellController::completeClose()
{
    if (m_closing)
        return;
    m_closeAnimating = false;
    finishClose();
}

void ShellController::handleCloseRequested()
{
    if (!m_window || m_closing || m_closeAnimating)
        return;
    if (m_closeConfirmVisible)
        return;
    if (!m_confirmCloseWithDownloads || !hasActiveDownloads()
        || m_options.quitAfterMs > 0) {
        requestCloseWithAnimation();
        return;
    }
    m_closeConfirmVisible = true;
    emit closeConfirmChanged();
}

void ShellController::respondCloseConfirm(bool close)
{
    if (!m_closeConfirmVisible)
        return;
    m_closeConfirmVisible = false;
    emit closeConfirmChanged();
    if (close)
        requestCloseWithAnimation();
}

void ShellController::activateWindow()
{
    if (!m_window)
        return;
    if (m_window->windowState() & Qt::WindowMinimized)
        m_window->showNormal();
    else if (!m_window->isVisible())
        m_window->show();
    m_window->raise();
    m_window->requestActivate();
    const HWND hwnd = reinterpret_cast<HWND>(m_window->winId());
    if (hwnd)
        SetForegroundWindow(hwnd);
}

bool ShellController::ensureSnapAssistWindow()
{
    if (m_snapAssistWindow)
        return true;
    if (!m_qml)
        return false;
    // Lazy: loaded on the first edge snap instead of at process start, so a
    // plain launch does not construct a second hidden QML window.
    m_qml->loadFromModule(QStringLiteral("Breezer"), QStringLiteral("SnapAssistWindow"));
    for (QObject *obj : m_qml->rootObjects()) {
        auto *w = qobject_cast<QQuickWindow *>(obj);
        if (w && w->objectName() == QStringLiteral("snapAssistWindow"))
            m_snapAssistWindow = w;
    }
    if (!m_snapAssistWindow)
        return false;
    m_snapAssistTimer = new QTimer(this);
    m_snapAssistTimer->setSingleShot(true);
    m_snapAssistTimer->setInterval(4000);
    connect(m_snapAssistTimer, &QTimer::timeout, this, [this]() {
        if (m_snapAssistWindow && m_snapAssistWindow->isVisible())
            hideSnapAssist(true);
    });
    m_snapAssistFocusTimer = new QTimer(this);
    m_snapAssistFocusTimer->setSingleShot(true);
    m_snapAssistFocusTimer->setInterval(160);
    connect(m_snapAssistFocusTimer, &QTimer::timeout, this, [this]() {
        if (!m_snapAssistWindow || !m_snapAssistWindow->isVisible())
            return;
        if (m_snapAssistWindow->isActive()) {
            m_snapAssistHadFocus = true;
            return;
        }
        if (!m_snapAssistHadFocus && m_snapAssistFocusRetries < 4) {
            ++m_snapAssistFocusRetries;
            forceForegroundQWindow(m_snapAssistWindow);
            m_snapAssistFocusTimer->start();
            return;
        }
        if (m_snapAssistHadFocus && m_snapAssistFocusRetries >= 2) {
            hideSnapAssist(true);
            return;
        }
        if (m_snapAssistFocusRetries < 4) {
            ++m_snapAssistFocusRetries;
            m_snapAssistFocusTimer->start();
        }
    });
    connect(m_snapAssistWindow, &QWindow::activeChanged, this, [this]() {
        if (!m_snapAssistWindow || !m_snapAssistWindow->isVisible())
            return;
        if (m_snapAssistWindow->isActive()) {
            m_snapAssistHadFocus = true;
            m_snapAssistFocusTimer->stop();
        } else {
            m_snapAssistFocusTimer->start();
        }
    });
    return true;
}

void ShellController::showSnapAssist(QObject *sourceObject, const QString &direction)
{
    if (!ensureSnapAssistWindow())
        return;
    auto *source = qobject_cast<QQuickWindow *>(sourceObject);
    if (!source || !source->isVisible())
        return;
    if (direction != QStringLiteral("left") && direction != QStringLiteral("right"))
        return;
    if (source->windowState() & Qt::WindowMinimized)
        return;

    if (g_snapAssistHost && g_snapAssistHost != this)
        g_snapAssistHost->hideSnapAssist(false);
    if (m_snapAssistWindow->isVisible())
        hideSnapAssist(false);

    const HWND sourceHwnd = reinterpret_cast<HWND>(source->winId());
    if (!sourceHwnd)
        return;

    const QRect avail = screenAvailableGeometry(source->x() + source->width() / 2,
                                                source->y() + source->height() / 2);
    const int minW = source->minimumWidth() > 0 ? source->minimumWidth() : 760;
    const int halfW = qMax(minW, avail.width() / 2);
    const QRect opposite = direction == QStringLiteral("left")
        ? QRect(avail.x() + avail.width() - halfW, avail.y(), halfW, avail.height())
        : QRect(avail.x(), avail.y(), halfW, avail.height());

    QVariantList items;
    QSet<HWND> seen;
    // Breezer windows first (minimized windows are valid targets: commit
    // restores them before applying the snapped rect).
    for (const QPointer<ShellController> &w : g_windows) {
        if (items.size() >= 8)
            break;
        if (!w || w == this || !w->m_window)
            continue;
        QQuickWindow *win = w->m_window;
        const bool min = (win->windowState() & Qt::WindowMinimized) != 0
            || win->visibility() == QWindow::Minimized;
        if (!win->isVisible() && !min)
            continue;
        const HWND h = reinterpret_cast<HWND>(win->winId());
        if (!h || h == sourceHwnd || seen.contains(h))
            continue;
        seen.insert(h);
        QVariantMap item;
        item.insert(QStringLiteral("hwnd"), hwndToString(h));
        item.insert(QStringLiteral("title"), win->title());
        item.insert(QStringLiteral("breezer"), true);
        items.append(item);
    }
    // Then other top-level app windows in z-order (EnumWindows order).
    struct ExtCtx {
        HWND source;
        QSet<HWND> *seen;
        QVariantList *items;
    };
    ExtCtx ctx{sourceHwnd, &seen, &items};
    EnumWindows(
        [](HWND h, LPARAM lp) -> BOOL {
            auto *c = reinterpret_cast<ExtCtx *>(lp);
            if (c->items->size() >= 8)
                return FALSE;
            if (h == c->source || c->seen->contains(h))
                return TRUE;
            if (!isSnapAssistCandidate(h))
                return TRUE;
            c->seen->insert(h);
            QVariantMap item;
            item.insert(QStringLiteral("hwnd"), hwndToString(h));
            item.insert(QStringLiteral("title"), windowTitleFor(h));
            item.insert(QStringLiteral("breezer"), false);
            c->items->append(item);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&ctx));

    const int panelW = qMin(384, qMax(300, opposite.width() - 48));
    int panelH = 52 + items.size() * 114 + 12;
    if (items.isEmpty())
        panelH = 116;
    panelH = qMin(panelH, qMax(160, opposite.height() - 48));
    const int panelX = opposite.x() + (opposite.width() - panelW) / 2;
    const int panelY = opposite.y() + (opposite.height() - panelH) / 2;

    m_snapAssistSourceHwnd = reinterpret_cast<quintptr>(sourceHwnd);
    m_snapAssistOppositeRect = opposite;
    m_snapAssistItems = items;
    m_snapAssistIndex = 0;
    m_snapAssistHadFocus = false;
    m_snapAssistFocusRetries = 0;
    emit snapAssistChanged();

    m_snapAssistWindow->setGeometry(panelX, panelY, panelW, panelH);
    m_snapAssistWindow->show();
    m_snapAssistWindow->raise();
    forceForegroundQWindow(m_snapAssistWindow);
    updateSnapAssistThumbnails();
    m_snapAssistFocusTimer->stop();
    m_snapAssistFocusTimer->start();
    m_snapAssistTimer->start();
    g_snapAssistHost = this;
}

void ShellController::snapAssistMove(int delta)
{
    const int n = m_snapAssistItems.size();
    if (n <= 0)
        return;
    m_snapAssistIndex = ((m_snapAssistIndex + delta) % n + n) % n;
    emit snapAssistChanged();
}

void ShellController::snapAssistSelect(int index)
{
    if (index < 0 || index >= m_snapAssistItems.size())
        return;
    if (index == m_snapAssistIndex)
        return;
    m_snapAssistIndex = index;
    emit snapAssistChanged();
}

void ShellController::snapAssistCommit()
{
    const int n = m_snapAssistItems.size();
    if (n <= 0 || m_snapAssistIndex < 0 || m_snapAssistIndex >= n) {
        hideSnapAssist(true);
        return;
    }
    const QVariantMap item = m_snapAssistItems.at(m_snapAssistIndex).toMap();
    const HWND target = stringToHwnd(item.value(QStringLiteral("hwnd")).toString());
    const bool isBreezer = item.value(QStringLiteral("breezer")).toBool();
    const QRect targetRect = m_snapAssistOppositeRect;
    hideSnapAssist(false);
    if (!target || !IsWindow(target))
        return;

    if (isBreezer) {
        for (const QPointer<ShellController> &w : g_windows) {
            if (!w || !w->m_window)
                continue;
            QQuickWindow *win = w->m_window;
            if (reinterpret_cast<HWND>(win->winId()) != target)
                continue;
            if ((win->windowState() & Qt::WindowMinimized)
                || win->visibility() == QWindow::Minimized)
                win->showNormal();
            QVariantMap rect;
            rect.insert(QStringLiteral("x"), targetRect.x());
            rect.insert(QStringLiteral("y"), targetRect.y());
            rect.insert(QStringLiteral("width"), targetRect.width());
            rect.insert(QStringLiteral("height"), targetRect.height());
            QMetaObject::invokeMethod(win, "applySnapGeometry", Q_ARG(QVariant, rect));
            forceForegroundQWindow(win);
            return;
        }
        return;
    }

    // External target: ask Windows itself to snap the window (Win+Left/Right)
    // so the OS owns native restore state; fall back to direct placement when
    // the target cannot be activated.
    const QScreen *screen = QGuiApplication::screenAt(targetRect.center());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    const QRect avail = screen ? screen->availableGeometry() : targetRect;
    const bool snapRight = targetRect.center().x() > avail.center().x();
    auto fallbackPlace = [target, targetRect]() {
        if (!IsWindow(target))
            return;
        if (IsIconic(target))
            ShowWindow(target, SW_RESTORE);
        QScreen *scr = QGuiApplication::screenAt(targetRect.center());
        if (!scr)
            scr = QGuiApplication::primaryScreen();
        const qreal dpr = scr ? scr->devicePixelRatio() : 1.0;
        SetWindowPos(target, nullptr,
                     qRound(targetRect.x() * dpr), qRound(targetRect.y() * dpr),
                     qRound(targetRect.width() * dpr), qRound(targetRect.height() * dpr),
                     SWP_NOZORDER | SWP_NOACTIVATE);
    };
    raiseWindowEx(target);
    QTimer::singleShot(60, this, [target, snapRight, fallbackPlace]() {
        if (!IsWindow(target))
            return;
        if (foregroundIsWindow(target)) {
            if (synthesizeWinArrow(snapRight))
                return;
        }
        raiseWindowEx(target);
        QTimer::singleShot(90, qApp, [target, snapRight, fallbackPlace]() {
            if (!IsWindow(target))
                return;
            if (foregroundIsWindow(target)) {
                if (synthesizeWinArrow(snapRight))
                    return;
            }
            fallbackPlace();
        });
    });
}

void ShellController::snapAssistCancel()
{
    hideSnapAssist(true);
}

void ShellController::hideSnapAssist(bool restoreSource)
{
    if (m_snapAssistTimer)
        m_snapAssistTimer->stop();
    if (m_snapAssistFocusTimer)
        m_snapAssistFocusTimer->stop();
    unregisterSnapAssistThumbnails();
    if (m_snapAssistWindow && m_snapAssistWindow->isVisible())
        m_snapAssistWindow->hide();
    const quintptr sourceKey = m_snapAssistSourceHwnd;
    const bool hadSource = sourceKey != 0;
    const bool hadItems = !m_snapAssistItems.isEmpty();
    m_snapAssistItems.clear();
    m_snapAssistIndex = 0;
    m_snapAssistSourceHwnd = 0;
    m_snapAssistOppositeRect = QRect();
    m_snapAssistHadFocus = false;
    m_snapAssistFocusRetries = 0;
    if (g_snapAssistHost == this)
        g_snapAssistHost.clear();
    if (hadItems || hadSource)
        emit snapAssistChanged();
    if (restoreSource && hadSource) {
        for (const QPointer<ShellController> &w : g_windows) {
            if (!w || !w->m_window)
                continue;
            if (reinterpret_cast<HWND>(w->m_window->winId())
                == reinterpret_cast<HWND>(sourceKey)) {
                forceForegroundQWindow(w->m_window);
                return;
            }
        }
        if (HWND source = reinterpret_cast<HWND>(sourceKey)) {
            if (IsWindow(source))
                raiseWindowEx(source);
        }
    }
}

void ShellController::unregisterSnapAssistThumbnails()
{
    for (quintptr thumb : m_snapAssistThumbnails) {
        if (thumb)
            DwmUnregisterThumbnail(reinterpret_cast<HTHUMBNAIL>(thumb));
    }
    m_snapAssistThumbnails.clear();
}

void ShellController::updateSnapAssistThumbnails()
{
    unregisterSnapAssistThumbnails();
    if (!m_snapAssistWindow || !m_snapAssistWindow->isVisible())
        return;
    const int n = m_snapAssistItems.size();
    if (n <= 0)
        return;
    const HWND dest = reinterpret_cast<HWND>(m_snapAssistWindow->winId());
    if (!dest)
        return;
    const qreal dpr = m_snapAssistWindow->screen()
        ? m_snapAssistWindow->screen()->devicePixelRatio()
        : 1.0;
    for (int i = 0; i < n && i < 8; ++i) {
        const HWND source = stringToHwnd(
            m_snapAssistItems.at(i).toMap().value(QStringLiteral("hwnd")).toString());
        if (!source || !IsWindow(source))
            continue;
        HTHUMBNAIL thumb = nullptr;
        if (SUCCEEDED(DwmRegisterThumbnail(dest, source, &thumb)) && thumb) {
            DWM_THUMBNAIL_PROPERTIES props{};
            props.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE | DWM_TNP_OPACITY
                | DWM_TNP_SOURCECLIENTAREAONLY;
            // Card i sits at (12, 52 + i*114); its thumbnail placeholder is
            // card-local (12, 6) size 172x96 — keep in sync with SnapAssistWindow.qml.
            const int xLogical = 24;
            const int yLogical = 52 + i * 114 + 6;
            props.rcDestination.left = qRound(xLogical * dpr);
            props.rcDestination.top = qRound(yLogical * dpr);
            props.rcDestination.right = props.rcDestination.left + qRound(172 * dpr);
            props.rcDestination.bottom = props.rcDestination.top + qRound(96 * dpr);
            props.fVisible = TRUE;
            props.opacity = 255;
            props.fSourceClientAreaOnly = TRUE;
            DwmUpdateThumbnailProperties(thumb, &props);
            m_snapAssistThumbnails.append(reinterpret_cast<quintptr>(thumb));
        }
    }
}

void ShellController::handleSecondInstance(const QString &message)
{
    const QList<tb::SecondInstanceMessage> msgs = tb::parseSecondInstanceMessages(message);
    if (msgs.isEmpty())
        return;
    bool openUrlSeen = false;
    for (const tb::SecondInstanceMessage &m : msgs) {
        switch (m.kind) {
        case tb::SecondInstanceMessage::OpenUrl:
            // Default-browser handoff: open the link in a new tab of the
            // existing window so an internal page or in-progress tab is kept.
            newTab(m.value);
            openUrlSeen = true;
            break;
        case tb::SecondInstanceMessage::OpenPath:
            if (QFileInfo::exists(m.value)) {
                openLocalPath(m.value);
                openUrlSeen = true;
            }
            break;
        case tb::SecondInstanceMessage::NewTab:
            newTab(m.value);
            openUrlSeen = true;
            break;
        case tb::SecondInstanceMessage::NewWindow:
            newWindow(m.value);
            break;
        case tb::SecondInstanceMessage::Settings:
            if (!openUrlSeen)
                openInternal(QStringLiteral("settings"));
            break;
        case tb::SecondInstanceMessage::Activate:
        default:
            break;
        }
    }
    activateWindow();
}

// ---------------------------------------------------------------------------
// Context menu
// ---------------------------------------------------------------------------

void ShellController::closeContextMenu()
{
    if (!m_contextMenuVisible)
        return;
    m_contextMenuVisible = false;
    emit contextMenuChanged();
}

void ShellController::inspectFromContextMenu()
{
    closeContextMenu();
    if (!m_devToolsEnabled)
        return;
    Tab *t = activeTab();
    if (t && t->internal.isEmpty() && t->engine)
        t->engine->openDevTools();
}

// ---------------------------------------------------------------------------
// Shortcuts
// ---------------------------------------------------------------------------

bool ShellController::handleShortcutKey(int key, int modifiers)
{
    return processShortcut(key, modifiers);
}

bool ShellController::handleVirtualKey(int vk, int modifiers)
{
    int key = 0;
    if (vk >= 'A' && vk <= 'Z')
        key = Qt::Key_A + (vk - 'A');
    else if (vk >= '0' && vk <= '9')
        key = Qt::Key_0 + (vk - '0');
    else {
        switch (vk) {
        case VK_LEFT: key = Qt::Key_Left; break;
        case VK_RIGHT: key = Qt::Key_Right; break;
        case VK_TAB: key = Qt::Key_Tab; break;
        case VK_ESCAPE: key = Qt::Key_Escape; break;
        case VK_DELETE: key = Qt::Key_Delete; break;
        case VK_F3: key = Qt::Key_F3; break;
        case VK_F5: key = Qt::Key_F5; break;
        case VK_F11: key = Qt::Key_F11; break;
        case VK_F12: key = Qt::Key_F12; break;
        case VK_OEM_PLUS: key = Qt::Key_Equal; break;
        case VK_OEM_MINUS: key = Qt::Key_Minus; break;
        case VK_ADD: key = Qt::Key_Plus; break;
        case VK_SUBTRACT: key = Qt::Key_Minus; break;
        default: return false;
        }
    }
    return processShortcut(key, modifiers);
}

bool ShellController::processShortcut(int key, int modifiers)
{
    const bool ctrl = (modifiers & Qt::ControlModifier) != 0;
    const bool shift = (modifiers & Qt::ShiftModifier) != 0;
    const bool alt = (modifiers & Qt::AltModifier) != 0;

    if (ctrl && !alt && key == Qt::Key_T) {
        if (shift)
            reopenClosedTab();
        else
            newTab();
        return true;
    }
    if (ctrl && !alt && key == Qt::Key_W) {
        closeTab(m_activeIndex);
        return true;
    }
    if (ctrl && !shift && !alt && key == Qt::Key_N) {
        newWindow();
        return true;
    }
    if (ctrl && !shift && !alt && key == Qt::Key_F) {
        openFind();
        return true;
    }
    if (ctrl && !alt && key == Qt::Key_G) {
        if (shift)
            findPrev();
        else
            findNext();
        return true;
    }
    if (!ctrl && !alt && key == Qt::Key_F3) {
        if (shift)
            findPrev();
        else
            findNext();
        return true;
    }
    if (ctrl && !shift && !alt && key == Qt::Key_P) {
        printPage();
        return true;
    }
    if (ctrl && !shift && !alt && key == Qt::Key_U) {
        viewSource();
        return true;
    }
    if (ctrl && !alt && (key == Qt::Key_Tab || key == Qt::Key_Backtab)) {
        const int n = m_tabs.size();
        const bool backwards = shift || key == Qt::Key_Backtab;
        if (n > 1)
            selectTab((m_activeIndex + (backwards ? -1 : 1) + n) % n);
        return true;
    }
    if (ctrl && !shift && !alt && key >= Qt::Key_1 && key <= Qt::Key_8) {
        const int idx = key - Qt::Key_1;
        if (idx < m_tabs.size())
            selectTab(idx);
        return true;
    }
    if (ctrl && !shift && !alt && key == Qt::Key_9) {
        if (!m_tabs.isEmpty())
            selectTab(m_tabs.size() - 1);
        return true;
    }
    if ((ctrl && !shift && !alt && key == Qt::Key_L) || (alt && key == Qt::Key_D)) {
        emit focusOmniboxRequested();
        return true;
    }
    if (key == Qt::Key_F5 || (ctrl && !shift && !alt && key == Qt::Key_R)) {
        reload();
        return true;
    }
    if (ctrl && shift && key == Qt::Key_R) {
        Tab *t = activeTab();
        if (t && t->internal.isEmpty() && t->engine)
            t->engine->reload(true);
        return true;
    }
    if (alt && key == Qt::Key_Left) {
        goBack();
        return true;
    }
    if (alt && key == Qt::Key_Right) {
        goForward();
        return true;
    }
    if (ctrl && (key == Qt::Key_Plus || key == Qt::Key_Equal)) {
        zoomIn();
        return true;
    }
    if (ctrl && key == Qt::Key_Minus) {
        zoomOut();
        return true;
    }
    if (ctrl && key == Qt::Key_0) {
        zoomReset();
        return true;
    }
    if (ctrl && !shift && !alt && key == Qt::Key_D) {
        openBookmarkDialog();
        return true;
    }
    if (ctrl && !shift && !alt && key == Qt::Key_J) {
        openInternal(QStringLiteral("downloads"));
        return true;
    }
    if (ctrl && !shift && !alt && key == Qt::Key_O) {
        openLocalFile();
        return true;
    }
    if (ctrl && !shift && !alt && key == Qt::Key_H) {
        openInternal(QStringLiteral("history"));
        return true;
    }
    if (ctrl && shift && !alt && key == Qt::Key_Delete) {
        openInternal(QStringLiteral("settings"));
        emit clearDataRequested();
        return true;
    }
    if (!ctrl && !alt && !shift && key == Qt::Key_F11) {
        toggleFullScreen();
        return true;
    }
    if (key == Qt::Key_F12 || (ctrl && shift && key == Qt::Key_I)) {
        if (m_devToolsEnabled) {
            Tab *t = activeTab();
            if (t && t->internal.isEmpty() && t->engine)
                t->engine->openDevTools();
        }
        return true;
    }
    if (key == Qt::Key_Escape && !ctrl && !alt && !shift) {
        if (m_contextMenuVisible) {
            closeContextMenu();
            return true;
        }
        if (m_externalDialogVisible) {
            respondExternal(false, false);
            return true;
        }
        if (m_permissionVisible) {
            respondPermission(0);
            return true;
        }
        if (m_bookmarkDialogVisible) {
            closeBookmarkDialog();
            return true;
        }
        if (m_findVisible) {
            closeFind();
            return true;
        }
        if (m_fullScreen) {
            exitFullScreen();
            return true;
        }
        if (isLoading()) {
            stopLoading();
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// Properties (derived from active tab)
// ---------------------------------------------------------------------------

QString ShellController::url() const
{
    const Tab *t = activeTab();
    return t ? t->url : QString();
}

QString ShellController::title() const
{
    const Tab *t = activeTab();
    return t ? t->title : QString();
}

bool ShellController::isLoading() const
{
    const Tab *t = activeTab();
    return t ? t->loading : false;
}

bool ShellController::canGoBack() const
{
    const Tab *t = activeTab();
    if (!t)
        return false;
    if (t->internal.isEmpty())
        return t->canGoBack;
    if (!isOpenableInternalPage(t->internal))
        return false;
    return t->historyIndex > 0;
}

bool ShellController::canGoForward() const
{
    const Tab *t = activeTab();
    if (!t)
        return false;
    if (t->internal.isEmpty())
        return t->historyIndex + 1 < t->history.size() || t->canGoForward;
    if (!isOpenableInternalPage(t->internal))
        return false;
    return t->historyIndex + 1 < t->history.size();
}

QString ShellController::internalPage() const
{
    const Tab *t = activeTab();
    return t ? t->internal : QString();
}

bool ShellController::contentPending() const
{
    const Tab *t = activeTab();
    return t && t->internal.isEmpty() && !t->engineReady;
}

QVariantList ShellController::tabs() const
{
    QVariantList out;
    for (int i = 0; i < m_tabs.size(); ++i) {
        const Tab &t = m_tabs.at(i);
        const QString title = t.title.isEmpty() ? pageTitle(t.internal) : t.title;
        QVariantMap m;
        m.insert(QStringLiteral("id"), t.id);
        m.insert(QStringLiteral("title"), title);
        m.insert(QStringLiteral("url"), t.url);
        m.insert(QStringLiteral("favicon"), t.favicon);
        m.insert(QStringLiteral("loading"), t.loading);
        m.insert(QStringLiteral("internal"), t.internal);
        m.insert(QStringLiteral("active"), i == m_activeIndex);
        m.insert(QStringLiteral("suspended"), t.suspended);
        m.insert(QStringLiteral("error"), t.internal == QLatin1String("error"));
        m.insert(QStringLiteral("letter"), tabLetter(title, t.url, t.internal));
        out.append(m);
    }
    return out;
}

// ---------------------------------------------------------------------------
// Probes (M0 regression surface; single-tab probe flows)
// ---------------------------------------------------------------------------

void ShellController::scheduleProbeAfterNavigation()
{
    if (m_probeScheduled)
        return;
    const bool hasProbe = !m_options.compatProbeFile.isEmpty()
        || !m_options.probeFile.isEmpty() || !m_options.evalFile.isEmpty()
        || !m_options.routeProbeFile.isEmpty() || m_options.downloadTest;
    if (!hasProbe)
        return;
    m_probeScheduled = true;

    if (!m_options.routeProbeFile.isEmpty()) {
        QTimer::singleShot(qMax(m_options.evalDelayMs, 3000), this,
                           [this]() { runRouteProbe(); });
        return;
    }
    if (m_options.downloadTest) {
        QTimer::singleShot(qMax(m_options.evalDelayMs, 2500), this,
                           [this]() { runDownloadTest(); });
        return;
    }

    const QString kind = !m_options.compatProbeFile.isEmpty()
        ? QStringLiteral("compat")
        : (!m_options.probeFile.isEmpty() ? QStringLiteral("viewport") : QStringLiteral("eval"));
    const int delay = kind == QLatin1String("eval") ? m_options.evalDelayMs : 300;
    QTimer::singleShot(delay, this, [this, kind]() {
        if (kind == QLatin1String("compat"))
            runCompatProbe();
        else if (kind == QLatin1String("viewport"))
            runViewportProbe();
        else
            runEvalProbe();
    });
}

QJsonObject ShellController::geometryReport() const
{
    QJsonObject window;
    if (m_window) {
        window.insert(QStringLiteral("geometryLogical"),
                      QJsonArray{m_window->x(), m_window->y(), m_window->width(),
                                 m_window->height()});
        const qreal dpr = m_window->devicePixelRatio();
        window.insert(QStringLiteral("devicePixelRatio"), dpr);
        window.insert(QStringLiteral("physicalSize"),
                      QJsonArray{qRound(m_window->width() * dpr),
                                 qRound(m_window->height() * dpr)});
        window.insert(QStringLiteral("visible"), m_window->isVisible());
    }
    const qreal dpr = m_window ? m_window->devicePixelRatio() : 1.0;
    const QRect physical = tb::logicalToPhysical(m_contentLogical, dpr);
    QJsonObject content;
    content.insert(QStringLiteral("logical"), rectFArray(m_contentLogical));
    content.insert(QStringLiteral("physical"), rectArray(physical));
    const Tab *t = activeTab();
    content.insert(QStringLiteral("controllerBounds"),
                   t && t->engine ? rectArray(t->engine->controllerBounds()) : QJsonArray());

    QJsonObject report;
    report.insert(QStringLiteral("runtime"), m_env ? m_env->runtimeVersion() : QString());
    report.insert(QStringLiteral("timestamp"),
                  QDateTime::currentDateTime().toString(Qt::ISODate));
    report.insert(QStringLiteral("url"), url());
    QJsonObject nav;
    nav.insert(QStringLiteral("success"), m_lastNavSuccess);
    nav.insert(QStringLiteral("webErrorStatus"), m_lastNavError);
    report.insert(QStringLiteral("navigation"), nav);
    report.insert(QStringLiteral("window"), window);
    report.insert(QStringLiteral("content"), content);
    return report;
}

bool ShellController::writeJson(const QString &path, const QJsonObject &object)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        qWarning() << "Breezer: cannot create dir for" << path;
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        qWarning() << "Breezer: cannot write" << path;
        return false;
    }
    file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
    return true;
}

void ShellController::runCompatProbe()
{
    WebView2Engine *engine = activeEngine();
    if (!engine) {
        finishAndQuit();
        return;
    }
    engine->executeScript(tb::compatProbeScript(), [this](const QString &raw, bool ok) {
        QJsonObject report = geometryReport();
        report.insert(QStringLiteral("probe"), QStringLiteral("compat"));
        report.insert(QStringLiteral("ok"), ok);
        report.insert(QStringLiteral("result"), tb::decodeExecuteScriptResult(raw));
        if (!ok)
            report.insert(QStringLiteral("raw"), raw);
        writeJson(m_options.compatProbeFile, report);
        finishAndQuit();
    });
}

void ShellController::runViewportProbe()
{
    WebView2Engine *engine = activeEngine();
    if (!engine) {
        finishAndQuit();
        return;
    }
    engine->executeScript(tb::viewportProbeScript(), [this](const QString &raw, bool ok) {
        QJsonObject report = geometryReport();
        report.insert(QStringLiteral("probe"), QStringLiteral("viewport"));
        report.insert(QStringLiteral("ok"), ok);
        report.insert(QStringLiteral("result"), tb::decodeExecuteScriptResult(raw));
        if (!ok)
            report.insert(QStringLiteral("raw"), raw);
        writeJson(m_options.probeFile, report);
        finishAndQuit();
    });
}

void ShellController::runEvalProbe()
{
    WebView2Engine *engine = activeEngine();
    if (!engine) {
        finishAndQuit();
        return;
    }
    QFile scriptFile(m_options.evalFile);
    if (!scriptFile.open(QIODevice::ReadOnly)) {
        qWarning() << "Breezer: cannot read eval script" << m_options.evalFile;
        finishAndQuit();
        return;
    }
    const QString script = QString::fromUtf8(scriptFile.readAll());
    engine->executeScript(script, [this, script, engine](const QString &raw, bool ok) {
        auto writeReport = [this](const QString &rawFirst, bool okFirst,
                                  const QString &rawSecond, bool okSecond) {
            QJsonObject report;
            report.insert(QStringLiteral("timestamp"),
                          QDateTime::currentDateTime().toString(Qt::ISODate));
            report.insert(QStringLiteral("url"), url());
            QJsonObject nav;
            nav.insert(QStringLiteral("success"), m_lastNavSuccess);
            nav.insert(QStringLiteral("webErrorStatus"), m_lastNavError);
            report.insert(QStringLiteral("navigation"), nav);
            report.insert(QStringLiteral("ok"), okFirst);
            report.insert(QStringLiteral("raw"), rawFirst);
            report.insert(QStringLiteral("result"), tb::decodeExecuteScriptResult(rawFirst));
            if (!rawSecond.isNull()) {
                report.insert(QStringLiteral("okSecond"), okSecond);
                report.insert(QStringLiteral("rawSecond"), rawSecond);
                report.insert(QStringLiteral("resultSecond"),
                              tb::decodeExecuteScriptResult(rawSecond));
            }
            if (!m_options.evalOutFile.isEmpty())
                writeJson(m_options.evalOutFile, report);
        };
        auto runSecond = [this, script, raw, ok, writeReport, engine]() {
            const int wait = m_options.evalRepeatDelayMs > 0 ? m_options.evalRepeatDelayMs : 1500;
            QTimer::singleShot(wait, this, [this, script, raw, ok, writeReport, engine]() {
                if (m_finished)
                    return;
                engine->executeScript(script, [this, raw, ok, writeReport](
                                                      const QString &raw2, bool ok2) {
                    writeReport(raw, ok, raw2, ok2);
                    finishAndQuit();
                });
            });
        };
        if (m_options.evalRepeatDelayMs <= 0 && m_options.clickSelector.isEmpty()) {
            writeReport(raw, ok, QString(), false);
            finishAndQuit();
            return;
        }
        if (m_options.clickSelector.isEmpty()) {
            runSecond();
            return;
        }
        const QString selectorJson = QString::fromUtf8(
            QJsonDocument(QJsonArray{m_options.clickSelector}).toJson(QJsonDocument::Compact));
        const QString rectScript = QStringLiteral(
            "(function(){var e=document.querySelector(%1); if(!e) return JSON.stringify({found:false});"
            "var r=e.getBoundingClientRect();"
            "return JSON.stringify({found:true,x:r.x+r.width/2,y:r.y+r.height/2});})()")
            .arg(selectorJson);
        engine->executeScript(rectScript, [this, raw, ok, runSecond, engine](
                                                 const QString &rawRect, bool okRect) {
            const QJsonObject rect = okRect
                ? tb::decodeExecuteScriptResult(rawRect).toObject()
                : QJsonObject();
            if (!rect.value(QStringLiteral("found")).toBool()) {
                runSecond();
                return;
            }
            engine->clickAt(rect.value(QStringLiteral("x")).toDouble(),
                            rect.value(QStringLiteral("y")).toDouble(),
                            [runSecond](bool) { runSecond(); });
        });
    });
}

void ShellController::runGrab()
{
    if (m_finished || !m_window)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(m_window->winId());
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOACTIVATE);
    SetForegroundWindow(hwnd);
    QCoreApplication::processEvents();
    Sleep(180);
    QCoreApplication::processEvents();

    const QRect frame = extendedFrame(hwnd);
    QImage img = captureScreenRect(frame);
    if (img.isNull() || imageLooksBlank(img))
        img = capturePrintWindow(hwnd, frame);

    SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

    if (img.isNull()) {
        qWarning() << "Breezer: window capture failed";
    } else if (!QDir().mkpath(QFileInfo(m_options.grabFile).absolutePath())
               || !img.save(m_options.grabFile)) {
        qWarning() << "Breezer: cannot save grab" << m_options.grabFile;
    } else {
        qInfo().noquote() << "Breezer: grabbed" << m_options.grabFile
                          << img.width() << "x" << img.height();
    }
    finishAndQuit();
}

void ShellController::runRouteProbe()
{
    WebView2Engine *engine = activeEngine();
    if (!engine) {
        finishAndQuit();
        return;
    }
    const QString script = QStringLiteral(
        "(function(){ return JSON.stringify(window.__routeProbe || {pending:true,"
        "title: document.title, href: location.href}); })()");
    engine->executeScript(script, [this, engine](const QString &raw, bool ok) {
        QJsonObject report = geometryReport();
        report.insert(QStringLiteral("probe"), QStringLiteral("route"));
        report.insert(QStringLiteral("ok"), ok);
        report.insert(QStringLiteral("routeHost"), m_options.routeHost);
        report.insert(QStringLiteral("routeDir"), m_options.routeDir);
        report.insert(QStringLiteral("result"), tb::decodeExecuteScriptResult(raw));
        report.insert(QStringLiteral("routeLog"), engine->routeLog());
        writeJson(m_options.routeProbeFile, report);
        finishAndQuit();
    });
}

void ShellController::runDownloadTest()
{
    auto startPolling = [this]() {
        m_downloadStartMs = QDateTime::currentMSecsSinceEpoch();
        pollDownloadTest(0);
    };
    WebView2Engine *engine = activeEngine();
    if (!engine) {
        finishAndQuit();
        return;
    }
    if (!m_options.evalFile.isEmpty()) {
        QFile scriptFile(m_options.evalFile);
        if (scriptFile.open(QIODevice::ReadOnly)) {
            const QString script = QString::fromUtf8(scriptFile.readAll());
            engine->executeScript(script, [startPolling](const QString &, bool) {
                startPolling();
            });
            return;
        }
    }
    startPolling();
}

void ShellController::pollDownloadTest(int quiet)
{
    if (m_finished)
        return;
    WebView2Engine *engine = activeEngine();
    const bool active = (engine && engine->hasActiveDownloads())
        || (g_downloadManager && g_downloadManager->hasActive());
    quiet = active ? 0 : quiet + 1;
    const qint64 elapsed = QDateTime::currentMSecsSinceEpoch() - m_downloadStartMs;
    if ((quiet >= 3 && elapsed >= 800) || elapsed >= 120000) {
        writeDownloadReport(active);
        finishAndQuit();
        return;
    }
    QTimer::singleShot(300, this, [this, quiet]() { pollDownloadTest(quiet); });
}

void ShellController::writeDownloadReport(bool stillActive)
{
    WebView2Engine *engine = activeEngine();
    QJsonArray events = g_downloadEvents;
    if (events.isEmpty() && engine)
        events = engine->downloadEvents();
    QJsonObject report;
    report.insert(QStringLiteral("timestamp"),
                  QDateTime::currentDateTime().toString(Qt::ISODate));
    report.insert(QStringLiteral("url"), url());
    report.insert(QStringLiteral("outDir"), m_options.downloadOutDir);
    report.insert(QStringLiteral("events"), events);
    report.insert(QStringLiteral("stillActive"), stillActive);

    QJsonArray files;
    QSet<QString> seen;
    for (const QJsonValue &value : events) {
        const QJsonObject ev = value.toObject();
        if (ev.value(QStringLiteral("kind")).toString() != QLatin1String("done"))
            continue;
        const QString path = ev.value(QStringLiteral("path")).toString();
        if (path.isEmpty() || seen.contains(path))
            continue;
        seen.insert(path);
        QJsonObject f;
        f.insert(QStringLiteral("name"), QFileInfo(path).fileName());
        f.insert(QStringLiteral("path"), path);
        f.insert(QStringLiteral("size"),
                 QFileInfo::exists(path) ? QFileInfo(path).size() : 0);
        f.insert(QStringLiteral("sha256"), ev.value(QStringLiteral("sha256")).toString());
        f.insert(QStringLiteral("via"), ev.value(QStringLiteral("via")).toString());
        files.append(f);
    }
    report.insert(QStringLiteral("files"), files);

    QJsonArray parts;
    QDir dir(m_options.downloadOutDir);
    for (const QString &name : dir.entryList(QStringList{QStringLiteral("*.part")}, QDir::Files))
        parts.append(name);
    report.insert(QStringLiteral("leftoverParts"), parts);
    writeJson(m_options.downloadJsonFile, report);
}

void ShellController::finishAndQuit()
{
    if (m_finished)
        return;
    m_finished = true;
    if (g_downloadManager)
        g_downloadManager->pauseAll();
    shutdown();
    QTimer::singleShot(350, qApp, []() { QCoreApplication::quit(); });
}

// ---------------------------------------------------------------------------
// Session restore / window close / tabs probe (M2)
// ---------------------------------------------------------------------------

void ShellController::scheduleSessionSave()
{
    if (m_sessionSavePending || m_closing || m_finished || m_shutdown)
        return;
    m_sessionSavePending = true;
    QTimer::singleShot(800, this, [this]() {
        m_sessionSavePending = false;
        if (!m_closing && !m_finished && !m_shutdown)
            writeSessionFile(false, nullptr);
    });
}

void ShellController::writeSessionFile(bool clean, ShellController *includeClosing)
{
    auto isProbeWindow = [](ShellController *sc) {
        return !sc->m_options.compatProbeFile.isEmpty() || !sc->m_options.probeFile.isEmpty()
            || !sc->m_options.tabsProbeFile.isEmpty() || !sc->m_options.evalFile.isEmpty()
            || !sc->m_options.routeProbeFile.isEmpty() || sc->m_options.downloadTest;
    };

    QVector<ShellController *> windows;
    for (const QPointer<ShellController> &w : g_windows) {
        if (w && !isProbeWindow(w) && w->m_restoreSession)
            windows.append(w);
    }
    if (includeClosing && !isProbeWindow(includeClosing) && includeClosing->m_restoreSession
        && !windows.contains(includeClosing))
        windows.append(includeClosing);
    if (windows.isEmpty())
        return;
    const QString configDir = windows.first()->m_options.configDir;

    QJsonArray windowArray;
    for (ShellController *sc : windows) {
        QJsonArray tabs;
        int activeOut = -1;
        for (int i = 0; i < sc->m_tabs.size(); ++i) {
            const Tab &t = sc->m_tabs.at(i);
            QJsonObject to;
            if (t.internal.isEmpty() && !t.url.isEmpty() && t.url != QLatin1String("about:blank")) {
                to.insert(QStringLiteral("url"), t.url);
                to.insert(QStringLiteral("title"), t.title);
            } else if (t.internal == QLatin1String("newtab")) {
                to.insert(QStringLiteral("internal"), QStringLiteral("newtab"));
            } else if (t.internal == QLatin1String("error") && !t.errorUrl.isEmpty()) {
                to.insert(QStringLiteral("url"), t.errorUrl);
                to.insert(QStringLiteral("title"), titleForUrl(t.errorUrl));
            } else {
                continue;
            }
            if (i == sc->m_activeIndex)
                activeOut = tabs.size();
            tabs.append(to);
        }
        if (tabs.isEmpty()) {
            QJsonObject to;
            to.insert(QStringLiteral("internal"), QStringLiteral("newtab"));
            tabs.append(to);
            activeOut = 0;
        }
        if (activeOut < 0)
            activeOut = 0;

        QJsonObject wo;
        QRect g;
        bool maximized = false;
        if (sc->m_window) {
            maximized = (sc->m_window->windowStates() & Qt::WindowMaximized) != 0;
            g = maximized && sc->m_normalGeometry.isValid() ? sc->m_normalGeometry
                                                            : sc->m_window->geometry();
        }
        wo.insert(QStringLiteral("geometry"),
                  QJsonArray{g.x(), g.y(), g.width(), g.height()});
        wo.insert(QStringLiteral("maximized"), maximized);
        wo.insert(QStringLiteral("tabs"), tabs);
        wo.insert(QStringLiteral("active"), activeOut);
        windowArray.append(wo);
    }

    QJsonObject root;
    root.insert(QStringLiteral("clean"), clean);
    root.insert(QStringLiteral("timestamp"),
                QDateTime::currentDateTime().toString(Qt::ISODate));
    root.insert(QStringLiteral("windows"), windowArray);

    QDir().mkpath(configDir);
    QFile f(sessionFilePath(configDir));
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
}

bool ShellController::loadSessionInto(LaunchOptions *forFirst, QVector<QJsonObject> *otherWindows)
{
    QFile f(sessionFilePath(m_options.configDir));
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    // A normal exit writes clean=true; only crash/kill/power-loss sessions
    // (clean=false from the periodic save) are restored on the next launch.
    if (root.value(QStringLiteral("clean")).toBool(false))
        return false;
    const QJsonArray windows = root.value(QStringLiteral("windows")).toArray();
    if (windows.isEmpty())
        return false;

    auto urlsFromWindow = [](const QJsonObject &w) {
        QStringList urls;
        for (const QJsonValue &v : w.value(QStringLiteral("tabs")).toArray()) {
            const QJsonObject t = v.toObject();
            const QString u = t.value(QStringLiteral("url")).toString();
            if (!u.isEmpty())
                urls.append(u);
            else if (t.value(QStringLiteral("internal")).toString() == QLatin1String("newtab"))
                urls.append(QStringLiteral("breezer://newtab"));
        }
        if (urls.isEmpty())
            urls.append(QStringLiteral("breezer://newtab"));
        return urls;
    };

    const QJsonObject first = windows.at(0).toObject();
    forFirst->restoreUrls = urlsFromWindow(first);
    forFirst->restoreActiveIndex = first.value(QStringLiteral("active")).toInt();
    const QJsonArray g = first.value(QStringLiteral("geometry")).toArray();
    if (g.size() == 4) {
        forFirst->restoreGeometry = QRect(g[0].toInt(), g[1].toInt(), g[2].toInt(), g[3].toInt());
        forFirst->hasRestoreGeometry = true;
        forFirst->restoreMaximized = first.value(QStringLiteral("maximized")).toBool();
    }
    for (int i = 1; i < windows.size(); ++i)
        otherWindows->append(windows.at(i).toObject());
    return true;
}

void ShellController::applyRestoredTabs(const QStringList &urls, int activeIndex)
{
    m_tabs.clear();
    for (const QString &url : urls) {
        Tab t;
        t.id = m_nextTabId++;
        const QString page = tb::internalPageFromUrl(url);
        if (url.isEmpty() || page == QLatin1String("newtab")) {
            t.internal = QStringLiteral("newtab");
            t.title = pageTitle(t.internal);
        } else if (isOpenableInternalPage(page)) {
            t.internal = page;
            t.url = url;
            t.title = pageTitle(page);
        } else {
            t.url = url;
            t.title = titleForUrl(url);
        }
        m_tabs.append(t);
    }
    if (m_tabs.isEmpty()) {
        Tab t;
        t.id = m_nextTabId++;
        t.internal = QStringLiteral("newtab");
        t.title = pageTitle(t.internal);
        m_tabs.append(t);
    }
    m_activeIndex = qBound(0, activeIndex, m_tabs.size() - 1);
    activateTab(m_tabs[m_activeIndex]);
    updateVisibility();
    applyBounds();
    syncActive(true);
}

void ShellController::saveWindowGeometry()
{
    if (m_isChild || !m_window || !m_settings)
        return;
    const bool nativeMax = (m_window->windowStates() & Qt::WindowMaximized) != 0;
    const bool shellMax = m_window->property("maximized").toBool();
    const bool shellSnapped = m_window->property("snapped").toBool();
    const bool maximized = nativeMax || shellMax;
    QRect g = m_window->geometry();
    if (shellMax || shellSnapped) {
        const QRectF nr = m_window->property("normalGeometry").toRectF();
        if (nr.isValid() && nr.width() >= 200 && nr.height() >= 150)
            g = nr.toRect();
        else if (m_normalGeometry.isValid())
            g = m_normalGeometry;
    } else if (maximized && m_normalGeometry.isValid()) {
        g = m_normalGeometry;
    }
    m_settings->setValue(QStringLiteral("window.geometry"),
                         QStringLiteral("%1,%2,%3,%4").arg(g.x()).arg(g.y()).arg(g.width()).arg(g.height()));
    m_settings->setValue(QStringLiteral("window.maximized"), maximized);
    m_settings->sync();
}

void ShellController::onWindowClosing()
{
    if (m_closing)
        return;
    m_closing = true;
    const HWND closingHwnd = m_window ? reinterpret_cast<HWND>(m_window->winId()) : nullptr;
    if (closingHwnd && g_snapAssistHost) {
        ShellController *host = g_snapAssistHost;
        bool involved = host == this;
        if (!involved) {
            for (const QVariant &v : host->m_snapAssistItems) {
                if (stringToHwnd(v.toMap().value(QStringLiteral("hwnd")).toString())
                    == closingHwnd) {
                    involved = true;
                    break;
                }
            }
        }
        if (involved)
            host->hideSnapAssist(false);
    }
    saveWindowGeometry();
    g_windows.removeAll(this);
    if (!g_windows.isEmpty()) {
        writeSessionFile(false, nullptr);
    } else {
        if (g_downloadManager)
            g_downloadManager->pauseAll();
        writeSessionFile(true, this);
    }
    shutdown();
}

void ShellController::runTabsProbe()
{
    QJsonObject report;
    report.insert(QStringLiteral("timestamp"),
                  QDateTime::currentDateTime().toString(Qt::ISODate));
    if (m_window) {
        const QRect g = m_window->geometry();
        report.insert(QStringLiteral("window"),
                      QJsonArray{g.x(), g.y(), g.width(), g.height()});
        report.insert(QStringLiteral("maximized"),
                      (m_window->windowStates() & Qt::WindowMaximized) != 0);
    }
    QJsonArray array;
    for (int i = 0; i < m_tabs.size(); ++i) {
        const Tab &t = m_tabs.at(i);
        QJsonObject o;
        o.insert(QStringLiteral("id"), t.id);
        o.insert(QStringLiteral("url"), t.url);
        o.insert(QStringLiteral("title"), t.title);
        o.insert(QStringLiteral("internal"), t.internal);
        o.insert(QStringLiteral("errorCode"), t.errorCode);
        o.insert(QStringLiteral("errorUrl"), t.errorUrl);
        o.insert(QStringLiteral("errorIsProxy"), t.errorProxy);
        o.insert(QStringLiteral("errorCrashed"), t.errorCrashed);
        o.insert(QStringLiteral("navEvents"), QJsonArray::fromStringList(t.navEvents));
        o.insert(QStringLiteral("active"), i == m_activeIndex);
        o.insert(QStringLiteral("loading"), t.loading);
        o.insert(QStringLiteral("canGoBack"), t.canGoBack);
        o.insert(QStringLiteral("canGoForward"), t.canGoForward);
        o.insert(QStringLiteral("hasEngine"), t.engine != nullptr);
        o.insert(QStringLiteral("engineReady"), t.engine && t.engine->isReady());
        o.insert(QStringLiteral("suspended"), t.engine && t.engine->isSuspended());
        o.insert(QStringLiteral("playingAudio"), t.engine && t.engine->isPlayingAudio());
        o.insert(QStringLiteral("visible"),
                 t.engine && (i == m_activeIndex) && t.internal.isEmpty());
        array.append(o);
    }
    report.insert(QStringLiteral("tabs"), array);
    report.insert(QStringLiteral("activeTab"), m_activeIndex);
    report.insert(QStringLiteral("statusText"), m_statusText);
    report.insert(QStringLiteral("findVisible"), m_findVisible);
    QJsonArray windows;
    for (const QPointer<ShellController> &w : g_windows) {
        if (w && w->m_window) {
            const QRect g = w->m_window->geometry();
            windows.append(QJsonArray{g.x(), g.y(), g.width(), g.height()});
        }
    }
    report.insert(QStringLiteral("openWindows"), windows);
    writeJson(m_options.tabsProbeFile, report);
    finishAndQuit();
}
