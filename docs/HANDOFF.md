# TenderBrowser HANDOFF（M0-a / M0-b / M1 / M2 / M3 完成）

- 日期：2026-12-25
- 状态：M0-a、M0-b 探针已跑通并留存结果；G1–G5 全部通过（限制项见下）；**M1（简化版）已落地并验证**（见 §6）；**M2 引擎功能已落地并验证**（见 §7）；**M3 路由与代理已落地并验证**（见 §8）；M4–M6 未开始。
- 结果归档：`docs/shots/m0-*.json`、`docs/shots/m0-04-grab-150pct.png`、`docs/shots/m1-*.png`、`docs/shots/m2-*`（截图 + JSON）
- 环境：WebView2 Runtime 159.0.4402.78；WebView2 SDK 1.0.3719.77（`~/.nuget/packages/microsoft.web.webview2`）；Qt 6.8.3 msvc2022_64；本机显示 1493×933 逻辑 @ 150%（物理 2240×1400）；VS 2022 Build Tools。

## 1. 门结果

| 门 | 结果 | 证据 |
|---|---|---|
| G1 B 站 | **通过（限制：1080p 需登录）** | `m0-05-bili-play.json`：video blob(MSE)、paused=false、readyState=4、currentTime 5.33→7.83、640×360、error=0、弹幕节点 6→13；`m0-02-compat-bili.json`：msAvc/msAac/msAvcHigh=true、secureContext=true、UA Chrome/159 Edg/159；`m0-06-bili-fullscreen.json`：CDP 点 `.bpx-player-ctrl-full` 后 `document.fullscreenElement=DIV.bpx-player-container`、播放继续（5.63→7.66）。1080P 选项存在但标“登录即享”，未登录最高 360P（站点登录策略，非引擎问题）。窗口级全屏扩展待 M2 接 `ContainsFullScreenElementChanged`。 |
| G2 路由 | **通过（限制：SW 绕过）** | `m0-07-route-localhost.json`：主文档替换（ctx=1）、`/app.js` 子资源执行、1 MiB 全量、Range `bytes=10-19`→206 `bytes 10-19/4096`（首字节 10、末 19）、`bytes=-5`→206、`bytes=99999-`→416、`/..%2fsecret.txt`→403（日志 path=`/../secret.txt`）、`/%2e%2e/secret.txt` 被 Chromium 规整为 `/secret.txt`→404、缺文件→404、非匹配 host 零影响。**实测 SW 脚本请求不经过 `WebResourceRequested`**（`routeLog` 无 `/sw.js`，注册报 “unknown error occurred when fetching the script”）；SW 缓存/直答预计同样绕过 → M3 需 CDP `Fetch` 兜底或对 SW 站点明示限制。 |
| G3 下载 | **通过** | `m0-11-download-gui.json` + 服务端日志：`DownloadStarting` 取消原生（Handled+Cancel）→ `CookieManager.GetCookies` 取到 HttpOnly `session=abc123` → `SimpleDownload` 带 Cookie 下载 5 MiB 成功、sha256 与源一致、无 `.part` 残留、无真名半截文件。`m0-12-download-blob-native.json`：blob 走原生回退（Handled=true、Cancel=false、`ResultFilePath=<out>/blob.txt.part`）→ COMPLETED 后改名 `blob.txt`（19 B）。`m0-10-download-headless.json`：无窗 `--download-probe` 退出码 0（sha 一致）；sha 不符退出码 2、HTTP 403 退出码 1 且保留 `.part`。 |
| G4 代理 | **通过** | `m0-08-proxy-ok.json`：`--proxy http://127.0.0.1:8899` 打开 `http://probe.invalid/index.html` 实际由本地代理返回（title “Proxy Probe OK”，代理日志记下 `GET http://probe.invalid/index.html`）。`m0-09-proxy-bad.json`：`--proxy http://127.0.0.1:9` → `navigation.success=false`、`webErrorStatus=9`（ERR_PROXY_CONNECTION_FAILED），错误页明确“代理服务器可能有问题/ERR_PROXY_CONNECTION_FAILED”，未静默直连。`--no-proxy` 已验证可用。 |
| G5 DPI/圆角 | **通过** | `m0-03-viewport.json`：内容逻辑 `[0,96,1280,724]` → 物理 `[0,144,1920,1086]`，controller bounds 一致；页面 `innerWidth/Height=1280/724`、`devicePixelRatio=1.5`。`m0-04-grab-150pct.png`：内容正好从物理 y=144 开始，四角 28 logical（42 px）圆角裁切干净，无白边/错位。 |

## 2. 工程形态（当前）

```
CMakeLists.txt  CMakePresets.json  .gitignore
src/main.cpp                     CLI/探针入口
src/shell/ShellController.*      QML 窗口 + content rect→WebView2 bounds + 截图 + 探针调度
src/engine/BrowserEngine.h       引擎无关接口
src/engine/WebView2Engine.*      WebView2 COM 宿主 + 事件桥 + 路由/下载探针
src/core/CompatProbe.*           codec/API 探针 JS
src/core/ProbeParse.*            ExecuteScript 结果解码 + 逻辑→物理像素换算
src/core/route/RouteProbeHelpers.*   MIME、路径安全、单区间 Range 解析
src/core/download/SimpleDownload.*   M0 单连接 Range 续传骨架（.part + 原子改名 + sha256）
qml/Expressive.qml               Tender 复制（tools/sync-tender-ui.ps1 哈希校验）
qml/BrowserWindow.qml            M0 最小 chrome（标签条 44 + 工具栏 52 + omnibox）
tests/test_core.cpp              9 个纯逻辑用例
tools/{package.ps1,sync-tender-ui.ps1}
docs/{SPEC.md,UIUX.md,HANDOFF.md,shots/}
```

CLI（M0 当前）：`--open-url`、`--compat-probe <json>`、`--probe <json>`、`--eval-file <js> --eval-out <json> [--eval-delay ms] [--eval-wait ms] [--click-selector css]`、`--grab-window <name> --grab-file <png> [--grab-delay ms]`、`--quit-after ms`、`--config-dir`、`--user-data-dir`、`--proxy <url>`、`--proxy-bypass`、`--no-proxy`、`--autoplay`、`--route-probe <json> --route-host <host> --route-dir <dir>`、`--download-test <url> --download-out <dir> --download-json <json>`、`--download-probe <url> --download-out <dir> --download-probe-json <json> [--sha256 HEX] [--streams N]`。

## 3. 构建 / 测试 / 部署

```powershell
cmake --preset windows-msvc-release
cmake --build --preset windows-msvc-release --target TenderBrowser TenderBrowserTests --parallel 8
ctest --preset windows-msvc-release --output-on-failure
powershell -ExecutionPolicy Bypass -File tools/package.ps1     # 构建 + windeployqt → dist/
```

- 注意：本机 git-bash 里给 exe 传 `PATH=C:/Qt/...` 常触发 STATUS_DLL_NOT_FOUND（0xC0000135）；用 PowerShell 设置 `$env:PATH` 后启动。
- 已部署 `dist/TenderBrowser.exe`（`windexployqt` 全量 Qt 运行时）；WebView2Loader 用 `WebView2LoaderStatic.lib` 静态链接，dist 无需 WebView2Loader.dll。
- 测试：`TenderBrowserTests.exe` 9 passed（解码、像素换算、MIME、路径逃逸、Range 解析）。
- 单元测试运行同样需 Qt bin 在 PATH（或打包后 dist 内运行）。

## 4. 实测踩到的坑与结论（必须带回后续里程碑）

1. **QML 会盖在 WebView2 子 HWND 上面**（Qt Quick 合成面在子 HWND 之上，透明窗口下透明像素才露出 WebView2）。
   - 结论：QML **只画 chrome**，内容矩形保持完全透明；不得给内容区铺背景/半透明层（与 SPEC airspace 一致）。
   - 圆角：顶部圆角由 QML chrome 画；WebView2 是矩形子窗口，底部两角靠 `SetWindowRgn(CreateRoundRectRgn)` 裁顶窗实现（`ShellController::applyWindowRegion`，最大化时清空 region，随 resize/DPI 重算）。`DWMWA_WINDOW_CORNER_PREFERENCE=DONOTROUND` + `DWMWA_BORDER_COLOR=NONE` 保留（同 Tender）。
2. **WebView2 `Bounds` 与 DPI**：用 `ICoreWebView2Controller3::put_BoundsMode(USE_RAW_PIXELS)` + `put_ShouldDetectMonitorScaleChanges(FALSE)` + `put_RasterizationScale(dpr)`，bounds 传物理像素（`logicalToPhysical` 按边取整防缝）。实测 `innerWidth=1280/724`、`dpr=1.5`。
3. **`ICoreWebView2EnvironmentOptions` 必须用 SDK 的 `CoreWebView2EnvironmentOptions` 并保持存活到异步创建回调之后**。自写最小实现（只 get/put AdditionalBrowserArguments）会让 `CreateCoreWebView2EnvironmentWithOptions` 永不回调（无 msedgewebview2 进程、无报错）；且 SDK 头里的 `__has_attribute` 被 Qt 兼容宏污染，include 前需 `#undef __has_attribute`（见 `WebView2Engine.cpp`）。options 成员挂在 `Impl::options`。
4. **SDK 头方法名**：此版 `ExecuteScript`（不是 `ExecuteScriptAsync`）；`GetCookies`；`add_DownloadStarting` 在 `ICoreWebView2_4`；`get_UserAgent` 在 `ICoreWebView2Settings2`；`get_CookieManager` 在 `ICoreWebView2_2`。
5. **`ExecuteScript` 返回值**是 JSON 编码后的值；脚本 `return JSON.stringify(obj)` 会得到双层编码字符串。`tb::decodeExecuteScriptResult` 用 `[json]` 包裹兼容顶层标量再解一层（单测覆盖）。
6. **HTML5 全屏需要真实用户手势（WebView2Feedback #944）**：CDP `Input.dispatchMouseEvent` 点击不够；先在 WebView 里发生一次真实 OS 点击后，CDP 点击 B 站全屏按钮即可进入（`document.fullscreenElement=DIV.bpx-player-container`）。纯脚本 `requestFullscreen()` 在无真实点击时报 “not granted”。M2 必须监听 `ContainsFullScreenElementChanged` 把窗口切全屏。
7. **Service Worker 注册请求不经过 `WebResourceRequested`**：被拦截 host 上 `navigator.serviceWorker.register('/sw.js')` 失败且 routeLog 无 `/sw.js`。M3 若要支持 SW 站点需 CDP `Fetch` 兜底或明示限制。
8. **原生下载 `ResultFilePath` 必须用 Windows 反斜杠路径**：传 `C:/.../blob.txt.part` 得 `INTERRUPT_REASON_FILE_FAILED`；`QDir::toNativeSeparators` 后成功。`DownloadStarting` 里建议文件名优先取 `get_ResultFilePath()` 的默认文件名（blob 的 URI 是 UUID，仅有 `Content-Disposition` 不够）。
9. **Chromium 对同一页面二次程序化下载会拦截**（“多个自动下载”）：第一次 `a.click()` 触发下载后，紧接着第二次 blob click 没有 `DownloadStarting`；分开两次测试均成功。验收/探针脚本一次只触发一个下载。
10. **Route 探针**：`WebResourceRequested` filter 用 `L"*"` + handler 内按 host 过滤（不匹配直接返回不改 response）；主文档/子资源/Range/416/HEAD、`..` 403 均按预期；Chromium 会先把 `/%2e%2e/` 规整成 `/`，编码斜杠 `/..%2f` 才会原样到达并被 403。
11. **代理**：WebView2 默认跟随系统代理（本机系统代理指向未运行的 Clash 端口时 example.com 报 ERR_CONNECTION_CLOSED）；`--no-proxy-server` 直连正常；`--proxy-server` + `--proxy-bypass-list` 生效；不可达代理错误页明确、不回落直连。观察：经代理时 WebView2 自身会向 `config.edge.skype.com` / `nav-edge.smartscreen.microsoft.com` 发 CONNECT 请求（M3 需决定是否用 flag 关闭这些后台请求）。
12. **WebView2 无边框窗口**：Qt Quick 透明窗口 + `Qt.FramelessWindowHint` 可正常承载 WebView2；截图验证走桌面 BitBlt（窗口置 TOPMOST+前台后），PrintWindow 作兜底。
13. `cmd /c` 与 Start-Process 空参数：PowerShell `Start-Process -ArgumentList` 遇到空字符串元素会直接参数校验失败（`--proxy-bypass ""` 改用非空值/不传）。

## 5. 未完成 / 下一步

- **M1**：✅ 按用户裁决**简化版**已落地（多标签、工具栏、omnibox、收藏夹/文件夹、缩放、下载页、设置页、右键检查、F11）——见 §6；未做的部分（omnibox 建议、120ms 几何动画、贴靠）见 §6.5。
- **M2**：✅ 已落地并验证（多窗口/弹窗策略、后台 suspend、标签拖拽/拖出、会话恢复、查找条、错误页、查看源代码、打印/内置 PDF、完整右键菜单、权限弹窗、外部协议、`ProcessFailed`、窗口级 HTML5 全屏）——见 §7；剩余细项（历史/书签页 UI、omnibox 建议等）见 §7.6。
- **M3**：✅ 已落地并验证（RouteRules/RouteHandler/LocalStaticServer/ProxyConfig、规则设置页/屏蔽页/本地站/命中日志/代理、热重载、`--route-test`）——见 §8；SW 站点仍按 M0 实测限制（WebResourceRequested 不覆盖 SW 应答）。
- M4：Flower 完整语义的分段引擎（AdaptivePool、Spans、条子/锁/续传、并发队列）替换 `SimpleDownload` 骨架；目标文件重名/`(1)`、暂停/取消。
- M5：SQLite（history/bookmarks/downloads/zoom/permissions）、session.json、清浏览数据、`tenderbrowser://diagnostics`。
- M6：默认浏览器注册与 `ms-settings:defaultapps?registeredAppUser=...`、`--assoc-probe`、单实例 `QLocalServer`、托盘/任务栏 AUMID/图标、打包安装脚本、`--uninstall-cleanup`。
- 依赖：M0 未加 QML 组件库（只复制了 `Expressive.qml`）；M1 按 UIUX 需要再同步 `qml/components/` 并扩展 `tools/sync-tender-ui.ps1` 清单。

## 6. M1（简化版）实现与验证（2026-12-24）

### 6.1 范围（用户裁决）

用户明确要求把 M1 简化到截图框选/勾选的功能：

- 框选：标签条（标签 + 新建 `+` + 窗口控制）、工具栏（后退/前进/刷新、omnibox + 星标）、**收藏夹栏（文件夹，如 学习/英语/…）**。
- 主菜单勾选：**缩放（`− 100% +` 与全屏）**、**下载**、**设置**。
- 页面右键菜单勾选：**检查（DevTools）**。
- "其他窗体壳、快捷键等不干预" → 由实现决定（保留 Tender 风格无边框/圆角/拖窗/双击最大化/F11 全屏/常用快捷键）。

### 6.2 已实现

- **多标签**：`ShellController` 持有 `QVector<Tab>`；每标签独立 `WebView2Engine`（共享 `WebView2Env` 环境/用户数据）。支持新建/关闭/切换、中键关闭、末标签关闭后自动新标签、最近关闭栈（`Ctrl+Shift+T`）、`Ctrl+Tab`/`Ctrl+Shift+Tab`/`Ctrl+1..9`。内部页标签（新标签/设置/下载）不创建 controller。
- **标签条/工具栏**：44 / 52 高；标签 168×36、favicon 首字母色块（站点 favicon 抓取留后续）、加载中底条；omnibox 聚焦全选并显示完整 URL、失焦省略 scheme、Enter 导航、Esc 还原；星标按钮（已收藏填充）。
- **omnibox 解析**（`src/core/Omnibox.*`）：显式 scheme / 本地路径 / localhost / IP / host-with-dot → URL；空格/中文/`?` → 搜索（bing/baidu/google/duckduckgo，默认 bing）；`tenderbrowser://newtab|settings|downloads` → 内部页。
- **收藏夹（书签，带文件夹）**：SQLite `browser.db` 新增 `bookmark_folders` 与 `bookmarks.folder_id`（`BrowserStore`）；书签栏显示文件夹 + 根书签（`folder_id=0`）；点文件夹弹独立 `Qt.Popup` 窗口列出其中书签；星标/`Ctrl+D` 打开收藏编辑对话框（独立窗口）：标题、URL、保存到书签栏/文件夹、新建文件夹、移除；无收藏或设置关闭时书签栏不占高度。
- **主菜单**（独立 popup 窗口）：缩放 `− 100% +`、全屏切换（F11）、下载（Ctrl+J → 下载页）、设置。缩放按站点持久化（`zoom` 表），步进 25–500%，主窗口与页面同步生效。
- **右键菜单**（`ContextMenuRequested` + 独立 popup 窗口）：勾选 检查（F12）→ `OpenDevToolsWindow()`；`browser.devTools=false` 时置灰。注意：WebView2 只在 `AreDefaultContextMenusEnabled=true` 时抛 `ContextMenuRequested`（M0 曾设为 false），现在保持 true 并由 handler `put_Handled(TRUE)` 全部接管。
- **下载**：每标签 engine 设置下载目录（默认 `%USERPROFILE%\Downloads`，`config.ini` 的 `browser.downloadDir` 可覆盖）→ `DownloadStarting`：可重放 http(s) GET 走 `SimpleDownload`（带 Cookie、`.part` 原子改名），blob/data 走原生回退（`.part` + 完成后改名）；`ShellController` 收集 `download-starting/progress/done/failed` 事件渲染下载页（进行中进度条、完成/失败、打开所在文件夹、清除已完成）。M0 `--download-test`/`--download-probe` 继续可用（事件字段保留）。
- **设置页**（`tenderbrowser://settings`，QML）：主题（跟随系统/浅色/深色，实时生效）、显示书签栏、减少动效、允许开发者工具、下载目录（打开）、关于（版本/WebView2/配置目录）。QSettings INI 键为 `[General]` 下 `theme.mode`、`motion.reduced`、`browser.bookmarksBar`、`browser.devTools`、`browser.downloadDir`（点号是键名的一部分，不要写成 `[browser]` 段）。
- **新标签页**（QML）：Tender 标题 + 搜索框（Enter 导航）+ 设置/下载快捷入口。
- **全屏**：F11 切全屏（隐藏 chrome，内容填满，Esc 退出）；HTML5 `ContainsFullScreenElementChanged` 也接同一开关。
- **快捷键**：QML `Shortcut`（chrome 焦点）+ WebView2 `AcceleratorKeyPressed`（页面焦点）双通道，都进 `ShellController::processShortcut`：Ctrl+T/W/Shift+T/Tab/1..9、Ctrl+L/Alt+D、F5/Ctrl+R/Ctrl+Shift+R、Alt+←/→、Ctrl+=/-/0、Ctrl+D、Ctrl+J、F11、F12/Ctrl+Shift+I、Esc（菜单→对话框→全屏→停止）。
- **窗体**：无边框透明窗口 + Tender 圆角（`SetWindowRgn`，最大化/全屏清空）、拖标签条空白移动、双击最大化、顶部/上角 resize 热区（内容区被 WebView2 子 HWND 覆盖，其余边缘的 resize 留后续）。
- **M0 探针回归**：`--compat-probe`/`--probe`/`--eval-file`/`--route-probe`/`--download-test`/`--grab-window` 全部保留，改走 active tab 的 engine。

### 6.3 新增/改动文件

```
新增: src/core/Omnibox.{h,cpp}       URL/搜索/内部页解析 + 单测
新增: src/core/BrowserStore.{h,cpp}   SQLite: bookmark_folders / bookmarks / zoom + 单测
新增: qml/NewTabPage.qml  qml/SettingsPage.qml  qml/DownloadsPage.qml
重写: src/engine/WebView2Engine.{h,cpp}  WebView2Env（共享环境）+ 每标签 engine（zoom/devtools/context menu/newWindow/accelerator/fullscreen/download events）
重写: src/shell/ShellController.{h,cpp}  多标签 + 书签 + 下载 + 设置 + 菜单/右键 + 快捷键 + 探针
重写: qml/BrowserWindow.qml               标签条/工具栏/omnibox/书签栏/主菜单/右键菜单/收藏对话框/文件夹弹层
改动: src/core/download/SimpleDownload.{h,cpp}  新增 progress 信号
改动: CMakeLists.txt / tests/test_core.cpp (12 tests)
```

### 6.4 验证（2026-12-24）

- 构建：`cmake --build --preset windows-msvc-release --target TenderBrowser TenderBrowserTests --parallel 8` 通过；`tools/package.ps1` 部署 `dist/`。
- 单测：`TenderBrowserTests.exe`（Qt bin 进 PATH）12 passed（含新增 Omnibox 解析 2 项、BrowserStore 书签/文件夹/zoom 1 项）。
- 探针回归：`--route-probe` 200 `/index.html` + 404 favicon；`--download-test` 事件 `download-starting → custom-start → download-progress → done`，文件 2,097,152 B，无 `.part` 残留。
- 真机（150% DPI，隔离 `--config-dir` + 本地 `python -m http.server`）：
  - 网页 + 书签栏（6 文件夹 + 根书签）截图 `m1-01-web.png`；空配置无书签时书签栏隐藏 `m1-05-fresh-nobar.png`。
  - 新标签页 `m1-02-newtab.png`；设置页亮/暗 `m1-03-settings.png` / `m1-06-settings-dark.png`（切深色实时生效，`config.ini` 写入 `theme.mode=dark`、`browser.bookmarksBar=false`）。
  - 主菜单 `m1-08-menu.png`：点 `+` 两次 100%→125%，页面同步放大，`zoom` 表落 `127.0.0.1=1.25`。
  - 右键菜单 `m1-09-context-menu.png`：点 检查 → 打开 `DevTools - 127.0.0.1:8765/index.html` 窗口，Alt+F4 关闭。
  - 收藏对话框 `m1-10-bookmark-dialog.png`：把测试页从书签栏移入「学习」文件夹并保存 → 书签栏根书签消失、学习文件夹保留；点「学习」弹文件夹弹层 → 点书签导航成功，标签/窗口标题回到正确文档标题（顺带修掉"重导航同标题时标题停在主机名"的 bug：`NavigationCompleted` 时重读 `DocumentTitle`）。
  - 下载：点页内 `sample.bin` 链接 → `downloads/sample.bin` 2 MiB，sha256 与源一致，无 `.part`；下载页显示 `已完成 · 2.0 MB`（`m1-07-downloads-done.png`）。
  - 多标签：`+` 新建新标签页 → 搜索框输入 `127.0.0.1:8765/index.html` 回车导航 → 两标签切换；`Ctrl+L`（页面焦点）聚焦 omnibox 全选 → 输入 `tenderbrowser://downloads` 回车；`Ctrl+W` 关当前标签回落另一标签。
  - `F11` 全屏 2240×1400（隐藏 chrome），`Esc` 还原 1920×1230。

### 6.5 已知限制（本次简化范围外，留给后续）

- 会话恢复/窗口几何记忆、历史页、omnibox 建议（历史/书签/标签）、站点 favicon 抓取（当前首字母色块）、标签拖拽重排/拖出成新窗口、标签悬停预览。
- 下载列表仅内存（重启消失）；暂停/继续/取消与 M4 分段引擎未做；下载 toast 无。
- 收藏：文件夹重命名/删除/排序 UI 未做（新建/移动/移除书签已有）；书签编辑 URL 已有但无导航栏外入口。
- 右键菜单只有「检查」；编辑/链接/图片/选区项未做。
- 设置页未含强调色选择、搜索引擎选择、默认浏览器、清浏览数据、路由/代理（M3/M5/M6）。
- 4 边/8 向 resize 仅顶部与上角；内容区边缘由 WebView2 子 HWND 接管，需要 `WM_NCHITTEST` 或 native child 处理后再补。
- `--open-url` 打开已存在实例的单实例转发（M6）未做。

## 7. M2 引擎功能实现与验证（2026-12-24）

### 7.1 已实现

- **多窗口 / 弹窗策略**：`ShellController` 改为共享 `WebView2Env` + `BrowserStore`（进程级单环境/单 SQLite，多 `ShellController` 窗口各自持有 QML 窗口与标签列表）。`Ctrl+N`、主菜单「新窗口」、右键「在新窗口中打开链接」、`window.open(url,'_blank', features)`（`WindowFeatures.HasPosition/HasSize` → 新窗口；否则新标签）均走 `newWindow()`；`IsUserInitiated=false` 的弹窗被拒绝并用独立 tool 窗 toast 提示「已阻止弹窗」。
- **标签**：拖拽重排（拖到目标标签位置松手 → `moveTab`，拖拽中 0.6 透明 + 目标高亮）、拖出标签条下沿 >40px 或窗外 → `detachTab` 新建窗口、滚轮在标签条循环切换；后台标签懒加载（恢复/后台创建不建 controller，切到才建）；隐藏超过 5 分钟（`--suspend-delay` 可覆盖）且未播放音频/无下载 → `ICoreWebView2_3::TrySuspend`（`--tabs-probe` 可读 `suspended`）；切回自动 `Resume`；`--tabs-probe <file> [--tabs-probe-delay ms]` 输出每标签状态。
- **会话恢复与窗口几何**：`session.json`（config 目录）记录所有窗口 `geometry/maximized/active/tabs`；运行中 800ms 防抖保存（`clean=false`），最后窗口关闭时写 `clean=true`；启动且 `browser.restoreSession=true` 时恢复窗口与标签（后台标签懒加载）；正常/异常退出都恢复；窗口大小位置同时写 `window.geometry` / `window.maximized`。设置页新增「启动恢复会话」开关。
- **页内查找**：布局内 `findBar`（44，推低内容区），`ICoreWebView2_28::get_Find` + `ICoreWebView2Environment15::CreateFindOptions`（高亮全部、屏蔽默认对话框）；150ms 防抖、`n/总数`、Enter/Shift+Enter、F3、Aa 区分大小写、Esc 关闭还焦点；无结果显示 error 色；切标签自动关查找条。
- **错误页**：导航失败进入 `tenderbrowser://error` 的 QML 错误页（隐藏内容 HWND），标题/说明/URL/错误码 + 重试 / 返回 / 用 Edge 打开；代理配置时附加代理提示；`ProcessFailed` → 页面进程崩溃错误页（可重载）；`NavigationCompleted` 状态 0 的取消/初始导航延迟 650ms 确认，避免覆盖真实错误状态。
- **查看源代码**：`Ctrl+U` / 菜单 / 右键 → CDP `Page.getFrameTree` + `Page.getResourceContent`（`ExecuteScript outerHTML` 兜底）→ `view-source` QML 页（等宽、行号、2MB 截断、复制全部）。
- **打印 / PDF**：`Ctrl+P`/菜单/右键 → `ICoreWebView2_16::ShowPrintUI(SYSTEM)`（系统打印对话框）；PDF 由 WebView2 内置查看器渲染（本地 `doc.pdf` 实测渲染并显示「Tender PDF Test」）。
- **右键菜单（完整版）**：链接（新标签/新窗口打开、复制地址、复制链接文字）、图片（新标签打开、图片另存为、复制图片地址）、选区/编辑（剪切/复制/粘贴/全选）、页面（后退/前进/刷新/打印/查看源代码/检查/用 Edge 打开此页）；按 `ContextMenuTarget` 的 `IsEditable/HasSelection/HasLinkUri/LinkUri/LinkText/SourceUri/PageUri/Kind` 与 `CanGoBack/Forward` 条件显示；编辑命令走 `execCommand`，粘贴走 CDP `Input.insertText`。
- **权限**：`PermissionRequested` 延迟响应 + 独立 420 宽 Tender 对话框（来源 chip、权限名、说明、阻止/仅此一次/始终允许）；「始终允许」持久化到 `browser.db` 的 `permissions(origin,kind,decision)`，下次同源直接放行；自动下载/自动播放等非提示类保持 WebView2 默认；请求排队不叠窗；Esc/关闭=阻止。
- **外部协议**：`NavigationStarting` 拦截非原生 scheme → `Cancel` + 独立对话框（记住选择）；允许后 `ShellExecuteW`；`protocol.<scheme>=allow|deny` 写入 config.ini；`file/javascript/vbscript/data/ms-msdt/search-ms` 永不外抛。
- **HTML5 全屏**：`ContainsFullScreenElementChanged` → 窗口 `showFullScreen` 隐藏全部 chrome，`Esc` 还原（B 站实测 2240×1400 → 1920×1230）。
- **新增 CLI**：`--new-tab <url>`（可重复，后台标签，用于 suspend 验证）、`--tabs-probe <file>`、`--tabs-probe-delay <ms>`、`--suspend-delay <ms>`。

### 7.2 新增 / 改动文件

```
新增: src/core/NavigationRules.{h,cpp}   scheme 分类、错误页文案/代理提示、权限名/来源、外部协议名与安全校验
新增: qml/ErrorPage.qml                 错误页（重试/返回/用 Edge 打开）
新增: qml/ViewSourcePage.qml            源代码页（行号/PlainText/复制全部）
改动: src/core/BrowserStore.{h,cpp}     permissions 表 + permissionDecision/setPermissionDecision
改动: src/engine/BrowserEngine.h         M2 接口：find/print/fetchSource/editingCommand/权限/外部协议/processFailed/suspend
改动: src/engine/WebView2Engine.{h,cpp}  Find API、PrintUI、CDP 源码、权限 deferral、外部协议拦截、ProcessFailed、上下文信息、音频状态、隐藏标签 TrySuspend/Resume
改动: src/shell/ShellController.{h,cpp} 多窗口共享 env/store、会话恢复/几何、查找、错误页、源码、权限/外部协议队列、完整右键动作、新快捷键、tabs-probe
改动: src/main.cpp                      --new-tab / --tabs-probe / --tabs-probe-delay / --suspend-delay
改动: qml/BrowserWindow.qml             findBar、标签拖拽/拖出/滚轮、主菜单扩展、完整右键菜单、权限/外部协议对话框、toast
改动: qml/SettingsPage.qml              「启动恢复会话」开关
改动: tests/test_core.cpp               15 tests（+ scheme/错误/权限/权限存储）
```

### 7.3 验证（2026-12-24，`dist/TenderBrowser.exe` 部署后复验）

- 构建：`cmake --build --preset windows-msvc-release --target TenderBrowser TenderBrowserTests --parallel 8` 通过；`tools/package.ps1` 部署 `dist/`（17:37 产物）。
- 单测：`TenderBrowserTests.exe -platform offscreen` → **15 passed**（含 `NavigationRules` 3 组新用例、`permissions` 表读写）。
- M0 探针回归：`--compat-probe` msAvc/msAac/msAvcHigh=true；`--route-probe --route-host route.test` 日志 `index.html 200 / pixel.svg 200 / favicon 404`（`m2-compat.json`、`m2-route.json`）。
- **查找条**：真机 `Ctrl+F` → 输入 `alpha` → 显示 `2/4`、页面 4 处高亮（`m2-01-findbar.png`）。
- **权限**：`request geolocation` → 权限框（`m2-02-permission.png`）→ 始终允许 → 页面 `geo ok 39.07…,117.11…`；`browser.db` 落 `('http://127.0.0.1:8766', 3, 1)`。
- **外部协议**：点 `mailto:` → 对话框（`m2-03-external.png`）→ 取消关闭；不自动拉起外部应用。
- **右键菜单**：链接上右键 → 链接 4 项 + 页面项（`m2-04-context.png`）；点「复制链接地址」后系统剪贴板 = `mailto:test@example.com?subject=Hello`。
- **弹窗策略**：页面自动 `window.open`（无手势）→ 被拒，tabs-probe `statusText='已阻止弹窗'`、标签仍 1 个（`m2-popup-blocked.json`）；带 `width/height` 的 `window.open` → 新窗口打开（页面 handle 为 null 属 `Handled=true` 预期）。
- **标签拖拽**：拖标签 2 到最左 → 顺序变为 Page Two / Tender M2 Test（`m2-10-tab-reorder.png`）；拖出标签条 → 同进程新窗口（3 窗口同 PID）；滚轮/中键/切换沿用。
- **后台 suspend**：`--open-url index --new-tab page2 --suspend-delay 500 --tabs-probe` → 标签 1 `visible=false, suspended=true`，标签 2 `visible=true, suspended=false`（`m2-suspend.json`）。
- **会话恢复**：强杀进程（`clean=false`，2 窗口）后无参启动 → 两窗口恢复且页面重新加载；GUI 点 X 正常关闭 → 进程退出、无 `msedgewebview2` 残留（剩余 7 个属系统 SearchHost）、`session.json` `clean=true` 且保留标签。
- **查看源代码**：`Ctrl+U` → 行号 + 原始 HTML 文本（`m2-05-viewsource.png`；已修 QML `Text` 自动富文本把 `<h1>` 渲染成大字的问题，强制 `Text.PlainText`）。
- **打印 / PDF**：`Ctrl+P` → 系统打印对话框「Microsoft Edge WebView2 - 打印」（WebView2 提示此应用不支持打印预览）；`--open-url doc.pdf` → 内置 PDF 查看器渲染 1/1 页（`m2-06-pdf.png`）。
- **错误页**：连 `http://127.0.0.1:1/` → `internal=error`；`--proxy http://127.0.0.1:9` 打开 `probe.invalid` → `errorIsProxy=true`，错误页附代理说明（`m2-09-proxy-error.png`、`m2-proxy-error.json`）。
- **B 站复测**（`--no-proxy`）：播放正常（`paused=false, readyState=4, blob`，currentTime 6.33→8.83），弹幕节点 8→16（`m2-bili-play.json`、`m2-07-bili.png`）；真实点击播放器后点全屏 → 窗口 2240×1400、chrome 隐藏、播放/弹幕继续（`m2-08-bili-fullscreen.png`）；`Esc` 回到 1920×1230。未登录最高 360P 限制同 M0。

### 7.4 真站矩阵（§11.2，2026-12-24；已测项记录结论）

| 站点 / 能力 | 结论 | 证据 / 备注 |
|---|---|---|
| B 站 | **通过** | 播放/弹幕/全屏/切回均验；1080p 需登录（站点策略） |
| 本地静态站 | **通过** | 本地 http 页面、SVG、Range/路由探针 200、PDF 内置查看器；MJS/WASM/MP4 Range 留 M3 全量规则 |
| 知乎 | 加载成功（重定向到 `/signin` 登录墙） | `m2-site-zhihu.json`：readyState=complete、WebGL=true；登录后内容未测 |
| 百度地图 | **通过（WebGL）** | `m2-site-baidumap.json`：`map.baidu.com/@13047444…`、canvas+WebGL=true；拖拽缩放未做手势验证 |
| 微博 | 未测（直连 302） | curl 302；需登录/重定向，未做功能验证 |
| TikTok 以外的抖音 | 未测 | 未拉起验证 |
| YouTube | **未验证（本机直连不可达）** | curl 直接 000（GFW），本轮未走代理；失败回退「用 Edge 打开」 |
| 腾讯视频 / 爱奇艺 / Netflix | 未测（DRM） | 不承诺 DRM；失败回退 Edge |
| 腾讯会议 Web / Google Meet | 未测 | 权限流程已具备；摄像头/屏幕共享未实测 |
| Photopea / Figma | 未测 | WASM/Canvas/拖入未做真站验证 |
| 百度网盘 / 大文件下载 | 未测 | M4 分段引擎后复测 |
| 银行 U 盾 / IE-only | **明确不支持** | 提供「用 Edge 打开」 |

### 7.5 M2 新踩的坑

1. **初始/空白导航的 `NavigationCompleted` 会先报 `status=0`**：若立即显示错误页会被后续真实失败覆盖成通用文案；改为 `status==0` 延迟 650ms 并用 `navGeneration` 校验，且已有 error 态时不再覆盖。本机 Runtime 159 对连接拒绝/代理失败常只给 0，错误页通过「代理已配置」补代理提示。
2. **后台标签在 controller ready 之前就被隐藏**：`setVisible(false)` 时 `ready=false` 直接 return，导致永不 suspend；在 `onControllerCreated` 末尾对 `!visible` 调 `scheduleSuspend()`。
3. **`QQuickWindow` 没有 `normalGeometry()`**（`QWidget` 才有）：自己跟踪 `m_normalGeometry`（非最大化/全屏时随 resize 更新）。
4. **QML `Text` 默认 `AutoText`**：查看源代码的行文本含 `<h1>` 会被渲染成富文本（出现大字重叠）；必须 `textFormat: Text.PlainText`。
5. **`window.open` 经 `put_Handled(TRUE)` 接管后页面拿到 null handle**（预期）；用 `WindowFeatures` 的 `HasPosition/HasSize` 判断是否新窗口。
6. **打印预览**：`ShowPrintUI(SYSTEM)` 弹出 WebView2 系统打印对话框，预览区显示「此应用不支持打印预览」。
7. **多窗口共享同一环境/Store**：不能每窗口各自 `CreateCoreWebView2EnvironmentWithOptions`；`g_env`/`g_store` 进程级共享，窗口关闭时只关自己的 controller。
8. **`--tabs-probe` 属 probe 模式会跳过会话恢复**；验证会话恢复需不带 probe 启动后看窗口/标题。
9. **`Ctrl+W` 在只有一个 view-source 标签时关掉后回新标签页**（正常），拖拽/验证前先确认真实标签数。

### 7.6 已知限制（M2 范围内未做 / 留给后续）

- 历史 / 书签页 UI、omnibox 建议（历史/书签/标签）、favicon 抓取、标签悬停预览与固定宽度（仍 168，无收缩/溢出箭头）、拖拽缩略预览、磁吸实时让位（当前松手落位 + 目标高亮）。→ M5 / 后续 M2 细项。
- 权限管理设置页、清浏览数据、强调色/搜索引擎设置、diagnostics 页 → M5。
- 外部协议「记住选择」与 `.html` 关联无设置页面入口；`--open`/`--new-window` 与单实例转发 → M6。
- 右键「图片另存为」为页内 anchor download 尽力而为；跨域 `download` 可能被站点忽略。
- 窗口级全屏与 F11 目前共用同一隐藏 chrome 行为（沿用 M1 设定）；WebView2 打印无内置预览。
- 会话恢复的 URL 标题在后台懒加载前由 host 推导；内部页（设置/下载/视图源代码/错误页）不恢复，只恢复普通 URL 与新标签页。
- 4 边/8 向 resize 仍仅顶部与上角（WebView2 子 HWND 覆盖内容边缘）。

## 8. M3 路由与代理实现与验证（2026-12-25）

### 8.1 已实现

- **规则模型**（`src/core/route/RouteRules.*`）：`routing.json` v1（host / hostSuffix / keyword / glob / regex；document / subresource / all；block / localPage / localSite / redirect；首个启用规则命中生效；glob→正则、regex 嵌套量词预检；`validateRule` 校验路径存在性；占位符 `{{HOST}}`/`{{URL}}`/`{{RULE}}`；`stripQuery`）。
- **请求处理**（`src/core/route/RouteHandler.*`）：`block` 文档→ Tender 风格内联屏蔽页（200 `text/html`，亮暗跟随 `prefers-color-scheme`，含主机/规则/URL 与「返回 / 编辑规则」），子资源→403 空体；`localPage` 读单文件并 HTML 转义占位符；`localSite` root 前缀 + `canonicalFilePath` 检查（拒 `..`/绝对路径/符号链接逃逸→403）、MIME 表、无扩展名回退 `fallback`、`HEAD`、单区间 Range（206/416 + `Content-Range`/`Accept-Ranges`）；`redirect` 仅文档（`NavigationStarting` 取消并跳转）。
- **本地静态服务**（`src/core/route/LocalStaticServer.*`）：`127.0.0.1:0` 随机端口 + 32 hex 一次性 token 路径前缀 `/t/<token>/<id>/`；`--open`/Ctrl+O/`file://` 按需启动；只读 GET/HEAD、Range、index.html、不列目录、拒 token 不符/越界/符号链接（403）。
- **代理**（`src/core/route/ProxyConfig.*`）：`proxy.mode=system|direct|custom`、host/port/bypass；`browserArguments()` 生成 `--no-proxy-server` 或 `--proxy-server=http://host:port` + `--proxy-bypass-list`（localhost/127.0.0.1 恒在列表）；`proxyForUrl()` 给下载引擎（system 走 `systemProxyForQuery`）；保存后提示重启生效；错误页代理不可达时给「改代理设置 / 切直连」。
- **引擎接入**（`WebView2Engine`）：仅在 `routing.enabled && 有启用规则` 时懒挂 `AddWebResourceRequestedFilter(L"*", ALL)` + handler（无规则零开销）；命中后 `GetDeferral()` → 线程池 `RouteHandler::handle` + 调 `CreateWebResourceResponse` 回 GUI 线程 `Complete()`；`< 512MB` 整读 body，大文件流式 `IStream`（`filePath/fileLength`）；`routeHit` 环形日志 200 条（去查询串）→ 路由页展示最近 100。
- **设置页**（`qml/RoutingPage.qml` + Settings「路由与代理」入口）：规则列表（开关/徽标/编辑/删除/上移下移/新建）、新建/编辑对话框（匹配类型/模式/作用域/动作/目标/fallback/占位符提示/路径选择）、测试条（URL → 命中规则与动作，不发请求）、命中日志 + 清空、代理区（跟随系统/直连/自定义 + host/port/bypass + 校验 + 保存重启提示）。主窗口「编辑规则」链接经 `internalNavigationRequested` 回到 `tenderbrowser://routing`。
- **热重载**：`QFileSystemWatcher` 监视 config 目录与 `routing.json`（原子替换后自动重挂），150ms 防抖；仅当内容变化才替换规则并同步所有窗口引擎；解析失败保留当前规则并提示。
- **CLI**：`--route-test <url> [--route-test-out <json>]` 输出 `matched/routingEnabled/ruleId/match/scope/action/target/fallback` 并退出。

### 8.2 验证（2026-12-25，`TenderBrowser.exe` 构建后实测）

- 构建通过；单测 `TenderBrowserTests.exe -platform offscreen` → **20 passed, 0 failed**（M3 新增：RouteRules 匹配/校验、RouteHandler block/localPage/localSite Range/HEAD/403、ProxyConfig 参数/校验/持久化、LocalStaticServer GET/206/403/404）。
- `--route-test`：`docs/shots/m3-route-test.json`（`http://site.test/index.html` → `r-site localSite`）；block 命中 `r-block`；`a.old.test` 命中 `r-redir` 且 target 展开；空配置 `docs/shots/m3-route-test-norules.json` → `matched:false`（无规则零影响）。
- 本地站点真机（`r-site` localSite → `site.test` 保留原 origin）：`docs/shots/m3-local-site.json` —— ES module `app.mjs` 执行（`mjs:true`、`text/javascript; charset=utf-8`）、`mod.wasm` fetch 200 + `WebAssembly.instantiate` 成功（`application/wasm`）、`clip.mp4` HEAD 200 `video/mp4` 300000、`Range: bytes=0-99` → 206 `bytes 0-99/300000`、长度 100、全量 GET 200/300000。
- 热重载：运行中把 `r-hot`（keyword `hotblock`, subresource, block）写入 `routing.json`，页面随后 `fetch('/hotblock.txt')` → 403（`docs/shots/m3-hot-reload.json`）。
- UI 截图（2026-12-24 已留存）：`m3-01-routing.png` 规则页、`m3-02-blocked.png` 屏蔽页、`m3-03-open-local.png` 本地打开、`m3-04-proxy-error.png` 代理错误页、`m3-05-rule-dialog.png` 规则编辑、`m3-06-routing-lower.png` 下部、`m3-07-test-box.png` 测试条、`m3-08-proxy-validation.png` 代理校验、`m3-09-proxy-saved.png` 代理保存、`m3-10-routing-hits.png` 命中日志。
- 遍历 403 / 416 / 符号链接：`RouteHandler` 单测覆盖（`routeHandlerLocalSiteRange`）；未在 WebView2 内再单独发一条 `..%2f` 请求（Chromium 会先规整 `/%2e%2e/`，编码斜杠 `/..%2f` 才会原样到达，M0 已实测）。

### 8.3 已知限制

- Service Worker 应答的请求不经过 `WebResourceRequested`（M0 实测，G2 已知限制）；启用规则的主机若以 SW 直答资源，路由不生效。SW 兜底（CDP `Fetch` 或注销 SW）未做。
- 正则匹配无 PCRE2 超时接口，仅用「嵌套量词」启发式拦截明显回溯风险。
- 代理修改在保存后重启浏览器生效（`m_proxyRestartPending` 提示）；SOCK5 不提供。
- 本地静态服务 token 为进程生命周期随机值，重启后旧 URL 失效；仅当前窗口打开路径注册的根可访问。
- 路由页未做「从命中日志一键屏蔽此站」按钮（规则对话框可手建）。

