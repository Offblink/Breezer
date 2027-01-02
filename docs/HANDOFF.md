# Breezer HANDOFF（M0-a / M0-b / M1 / M2 / M3 / M4 / M5 / M6 完成）

- 日期：2026-12-25
- 状态：M0-a、M0-b 探针已跑通并留存结果；G1–G5 全部通过（限制项见下）；**M1（简化版）已落地并验证**（见 §6）；**M2 引擎功能已落地并验证**（见 §7）；**M3 路由与代理已落地并验证**（见 §8）；**M4 分段下载引擎已落地并验证**（见 §9）；**M5 数据与诊断已落地并验证**（见 §10）；**M6 默认浏览器与发布 + M5 余项已落地并验证**（见 §11）；全部里程碑完成。
- 结果归档：`docs/shots/m0-*.json`、`docs/shots/m0-04-grab-150pct.png`、`docs/shots/m1-*.png`、`docs/shots/m2-*`、`docs/shots/m3-*`、`docs/shots/m4-*`、`docs/shots/m5-*.png`、`docs/shots/m6-*`（截图 + JSON）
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
cmake --build --preset windows-msvc-release --target Breezer BreezerTests --parallel 8
ctest --preset windows-msvc-release --output-on-failure
powershell -ExecutionPolicy Bypass -File tools/package.ps1     # 构建 + windeployqt → dist/
```

- 注意：本机 git-bash 里给 exe 传 `PATH=C:/Qt/...` 常触发 STATUS_DLL_NOT_FOUND（0xC0000135）；用 PowerShell 设置 `$env:PATH` 后启动。
- 已部署 `dist/Breezer.exe`（`windexployqt` 全量 Qt 运行时）；WebView2Loader 用 `WebView2LoaderStatic.lib` 静态链接，dist 无需 WebView2Loader.dll。
- 测试：`BreezerTests.exe` 9 passed（解码、像素换算、MIME、路径逃逸、Range 解析）。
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
- **M4**：✅ 已落地并验证（Flower 语义分段引擎 DownloadProbe/DownloadLanding/DownloadEngine/DownloadManager 替换 SimpleDownload；并发队列、暂停/继续/取消/重试、`.part` 条子/锁/接续、downloads 表、下载页与设置 UI、CLI 探针）——见 §9。
- **M5**：✅ 已落地并验证（history 表与历史页、书签管理页、omnibox 本地建议、favicon、清浏览数据、诊断页、强调色/搜索引擎、权限管理、下载移除记录、下载完成 Toast、新标签页常用站点）——见 §10。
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
- **omnibox 解析**（`src/core/Omnibox.*`）：显式 scheme / 本地路径 / localhost / IP / host-with-dot → URL；空格/中文/`?` → 搜索（bing/baidu/google/duckduckgo，默认 bing）；`breezer://newtab|settings|downloads` → 内部页。
- **收藏夹（书签，带文件夹）**：SQLite `browser.db` 新增 `bookmark_folders` 与 `bookmarks.folder_id`（`BrowserStore`）；书签栏显示文件夹 + 根书签（`folder_id=0`）；点文件夹弹独立 `Qt.Popup` 窗口列出其中书签；星标/`Ctrl+D` 打开收藏编辑对话框（独立窗口）：标题、URL、保存到书签栏/文件夹、新建文件夹、移除；无收藏或设置关闭时书签栏不占高度。
- **主菜单**（独立 popup 窗口）：缩放 `− 100% +`、全屏切换（F11）、下载（Ctrl+J → 下载页）、设置。缩放按站点持久化（`zoom` 表），步进 25–500%，主窗口与页面同步生效。
- **右键菜单**（`ContextMenuRequested` + 独立 popup 窗口）：勾选 检查（F12）→ `OpenDevToolsWindow()`；`browser.devTools=false` 时置灰。注意：WebView2 只在 `AreDefaultContextMenusEnabled=true` 时抛 `ContextMenuRequested`（M0 曾设为 false），现在保持 true 并由 handler `put_Handled(TRUE)` 全部接管。
- **下载**：每标签 engine 设置下载目录（默认 `%USERPROFILE%\Downloads`，`config.ini` 的 `browser.downloadDir` 可覆盖）→ `DownloadStarting`：可重放 http(s) GET 走 `SimpleDownload`（带 Cookie、`.part` 原子改名），blob/data 走原生回退（`.part` + 完成后改名）；`ShellController` 收集 `download-starting/progress/done/failed` 事件渲染下载页（进行中进度条、完成/失败、打开所在文件夹、清除已完成）。M0 `--download-test`/`--download-probe` 继续可用（事件字段保留）。
- **设置页**（`breezer://settings`，QML）：主题（跟随系统/浅色/深色，实时生效）、显示书签栏、减少动效、允许开发者工具、下载目录（打开）、关于（版本/WebView2/配置目录）。QSettings INI 键为 `[General]` 下 `theme.mode`、`motion.reduced`、`browser.bookmarksBar`、`browser.devTools`、`browser.downloadDir`（点号是键名的一部分，不要写成 `[browser]` 段）。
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

- 构建：`cmake --build --preset windows-msvc-release --target Breezer BreezerTests --parallel 8` 通过；`tools/package.ps1` 部署 `dist/`。
- 单测：`BreezerTests.exe`（Qt bin 进 PATH）12 passed（含新增 Omnibox 解析 2 项、BrowserStore 书签/文件夹/zoom 1 项）。
- 探针回归：`--route-probe` 200 `/index.html` + 404 favicon；`--download-test` 事件 `download-starting → custom-start → download-progress → done`，文件 2,097,152 B，无 `.part` 残留。
- 真机（150% DPI，隔离 `--config-dir` + 本地 `python -m http.server`）：
  - 网页 + 书签栏（6 文件夹 + 根书签）截图 `m1-01-web.png`；空配置无书签时书签栏隐藏 `m1-05-fresh-nobar.png`。
  - 新标签页 `m1-02-newtab.png`；设置页亮/暗 `m1-03-settings.png` / `m1-06-settings-dark.png`（切深色实时生效，`config.ini` 写入 `theme.mode=dark`、`browser.bookmarksBar=false`）。
  - 主菜单 `m1-08-menu.png`：点 `+` 两次 100%→125%，页面同步放大，`zoom` 表落 `127.0.0.1=1.25`。
  - 右键菜单 `m1-09-context-menu.png`：点 检查 → 打开 `DevTools - 127.0.0.1:8765/index.html` 窗口，Alt+F4 关闭。
  - 收藏对话框 `m1-10-bookmark-dialog.png`：把测试页从书签栏移入「学习」文件夹并保存 → 书签栏根书签消失、学习文件夹保留；点「学习」弹文件夹弹层 → 点书签导航成功，标签/窗口标题回到正确文档标题（顺带修掉"重导航同标题时标题停在主机名"的 bug：`NavigationCompleted` 时重读 `DocumentTitle`）。
  - 下载：点页内 `sample.bin` 链接 → `downloads/sample.bin` 2 MiB，sha256 与源一致，无 `.part`；下载页显示 `已完成 · 2.0 MB`（`m1-07-downloads-done.png`）。
  - 多标签：`+` 新建新标签页 → 搜索框输入 `127.0.0.1:8765/index.html` 回车导航 → 两标签切换；`Ctrl+L`（页面焦点）聚焦 omnibox 全选 → 输入 `breezer://downloads` 回车；`Ctrl+W` 关当前标签回落另一标签。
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
- **错误页**：导航失败进入 `breezer://error` 的 QML 错误页（隐藏内容 HWND），标题/说明/URL/错误码 + 重试 / 返回 / 用 Edge 打开；代理配置时附加代理提示；`ProcessFailed` → 页面进程崩溃错误页（可重载）；`NavigationCompleted` 状态 0 的取消/初始导航延迟 650ms 确认，避免覆盖真实错误状态。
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

### 7.3 验证（2026-12-24，`dist/Breezer.exe` 部署后复验）

- 构建：`cmake --build --preset windows-msvc-release --target Breezer BreezerTests --parallel 8` 通过；`tools/package.ps1` 部署 `dist/`（17:37 产物）。
- 单测：`BreezerTests.exe -platform offscreen` → **15 passed**（含 `NavigationRules` 3 组新用例、`permissions` 表读写）。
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

- 历史 / 书签页 UI、omnibox 建议（历史/书签/标签）、favicon 抓取、拖拽缩略预览、磁吸实时让位（当前松手落位 + 目标高亮）。→ M5 / 后续 M2 细项。
- 标签栏溢出（2027-01-01 已做，参考 Tender 任务栏）：标签先统一收缩 168→40（<76 纯图标），仍放不下时横向滚动——左右各留 22px 箭头槽（不压标签）、滚轮在溢出时横滚 / Ctrl+滚轮切标签、活动标签自动滚入视野、悬停显示完整标题 tooltip（tabTipWindow）。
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
- **设置页**（`qml/RoutingPage.qml` + Settings「路由与代理」入口）：规则列表（开关/徽标/编辑/删除/上移下移/新建）、新建/编辑对话框（匹配类型/模式/作用域/动作/目标/fallback/占位符提示/路径选择）、测试条（URL → 命中规则与动作，不发请求）、命中日志 + 清空、代理区（跟随系统/直连/自定义 + host/port/bypass + 校验 + 保存重启提示）。主窗口「编辑规则」链接经 `internalNavigationRequested` 回到 `breezer://routing`。
- **热重载**：`QFileSystemWatcher` 监视 config 目录与 `routing.json`（原子替换后自动重挂），150ms 防抖；仅当内容变化才替换规则并同步所有窗口引擎；解析失败保留当前规则并提示。
- **CLI**：`--route-test <url> [--route-test-out <json>]` 输出 `matched/routingEnabled/ruleId/match/scope/action/target/fallback` 并退出。

### 8.2 验证（2026-12-25，`Breezer.exe` 构建后实测）

- 构建通过；单测 `BreezerTests.exe -platform offscreen` → **20 passed, 0 failed**（M3 新增：RouteRules 匹配/校验、RouteHandler block/localPage/localSite Range/HEAD/403、ProxyConfig 参数/校验/持久化、LocalStaticServer GET/206/403/404）。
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


## 9. M4 分段下载引擎实现与验证（2026-12-25）

### 9.1 已实现

- **`src/core/download/DownloadProbe.*`**（Flower `probe.py` 移植）：`HEAD` 先行；HEAD 不可用/无长度/无 `Accept-Ranges: bytes` → `Range: bytes=0-0` 探测（206 读 `Content-Range` 总长并确认 Range，200 取 `Content-Length` 并判不支持 Range）；`filename*`（RFC 5987，UTF-8/ISO-8859-1）→ `filename=` → URL 末段；Windows 非法字符/控制字符清洗与首尾空白/点裁剪；`Content-Disposition: ../../etc/passwd` → `passwd`；`DownloadProber` 异步信号 `finished(DownloadProbeResult{url,size,ranges,filename,status,contentType,ok,error})`。
- **`src/core/download/DownloadLanding.*`**（Flower `landing.py` 移植）：`Spans` 并集（合并相邻、`bytes/covers/endOfRun`）；`<目标>.<tag>.part`、`<目标>.part.json`（`version/source/size/sha256/part/spans/saved`）、`<目标>.part.lock`（Win32 `LockFileEx` 非阻塞 1 字节，进程死内核自动释放）；`PartRecord::matches` 校验 source/size/sha256；`adopt()` 接管（不匹配则连同旧 part 丢弃；他进程持锁时不碰盘；`resumable=false` 丢弃）；`persist()` 每 2s 节流、只在落盘后记录；`commit()` 校验 `size == expect` 且 `covers(0, expect)` 才 `MoveFileExW` 改名，目标已存在按 `name (2).ext` 让位；`discard()` 删 part+条子+锁；`forget()` 清条子并删旧记录的孤儿 part。
- **`src/core/download/DownloadEngine.*`**（Flower `engine.py` 移植，异步 QNetworkAccessManager 实现）：`downloadWindows/downloadPieces/plannedDownloadStreams`；`SegmentedDownload`——probe → 首个分片 Range 校验（206 起止校验失败按整文件单流；200 直接把该校验响应转为整文件单流）→ 分片队列 + 流池：`START_STREAMS=2`、`MAX_STREAMS=16`、`CHUNKS_PER_STREAM=4`、`STREAM_CHUNK=256KiB`、`MIN_WINDOW_BYTES=4MiB`、`WINDOW_ATTEMPTS=3`、`RETRY_WAIT=0.5s*attempt`、`ADAPT_INTERVAL=1s`、`RATE_WINDOW=5s`、`ADAPT_GAIN=5%`；`< 4MiB` 或服务器不支持 Range → 单流且不写 sidecar；分片短体从盘上前沿重试并计 stall；stall 降流且不再回升、健康链路按速率增益加流；416 → 丢弃并从 probe 重探一次（二次 416 失败）；暂停留 part（`persist(force)`）、继续接管（或内存里续跑）、取消删 part；失败有已下字节留 part+条子，否则清；可选 `sha256` 校验（不符 → `finished(ok=false, exitCode=2)`，文件保留在真名）；事件数组 `probe/resumed/progress/done/stopped/failed`。
- **`src/core/download/DownloadManager.*`**：进程级下载队列；`browser.downloadConcurrency` 默认 3（超出排队）；每任务 `pause/resume/cancel/retry`；给 UI 的事件 `download-progress {received,total,streams,speed,state}/download-stopped/done/failed`（done 带整文件 sha256）。
- **WebView2 接入**（`WebView2Engine`）：`DownloadStarting` 对 http/https **先 `GetDeferral` → 取 Cookie（含 HttpOnly）→ `DownloadProber`**：`ok && 2xx && 不是 HTML 登录页` → `Handled+Cancel`、发 `download-starting(engine=segmented)`、发 `segmentedDownloadRequested(job{key,url,target,cookie,referer,userAgent})`；probe 失败 / 401/403/4xx / HTML 登录页 / 关闭分段 / blob:data: → `Handled+Cancel(FALSE)` + `ResultFilePath=<target>.part` 原生下载（完成后改名）；`setDownloadConfig(segmentedEnabled, streams)` 由 Shell 下发。移除 `SimpleDownload`。
- **Shell**：全局 `DownloadManager`；`onDownloadEvent` 处理 progress/stopped/starting/done/failed 并把行写入 `browser.db` 的 `downloads` 表（`BrowserStore::recordDownload/downloads/markUnfinishedDownloadsPaused/clearDownloads`，启动时未完成行改 paused 并加载历史到下载页）；`pauseDownload/resumeDownload/cancelDownload/retryDownload`（历史行 paused 继续时按 url/target 重新入队并接管 `.part`）；设置 `browser.downloadStreams`（1–16 默认 4）、`browser.downloadConcurrency`（1–8 默认 3）、`browser.downloadSegmented`（默认 true），改流数即时下发到所有引擎。
- **UI**：`DownloadsPage.qml` 状态文案扩展（进行中：已收/总量/速度/流数、排队中、已暂停·已保存 X（可续传）、已取消、失败原因）；进度条 paused 用 `outline`；按钮 暂停/继续/重试/取消/打开所在文件夹；`SettingsPage.qml` 下载区新增 分段下载引擎 Toggle、单任务流数上限 −/＋、并发下载任务 −/＋。
- **CLI**：`--download-probe <url> --download-out <dir> --download-probe-json <file> [--sha256 HEX] [--streams N] [--no-proxy|--proxy URL]` 改走 `SegmentedDownload`：报告含 `probe/stats/sha256/expectedSha256/events/path/exitCode`；退出码 `0 成功 / 1 失败 / 2 校验不符 / 130 停止`、超 300s 记 `timedOut`。`--download-test` 汇总全局下载事件（segmented + native）。

### 9.2 验证（2026-12-25，`dist/Breezer.exe` 最终构建复验）

- 构建：`cmake --build --preset windows-msvc-release --target Breezer BreezerTests --parallel 8`；`dist/` 已更新（`windexployqt` 资产未变）。
- 单测：`BreezerTests.exe -platform offscreen` → **36 passed, 0 failed**（新增 16 个：`downloadWindowsAndPieces`、`downloadNames`、`downloadProbeHosts`、`spansAndLandingCommit`、`landingRecordsAndLocks`、`downloadDroppedPieceResumesFromFrontier`、`downloadServerIgnoresRangeUsedAsSingleStream`、`downloadPauseResumeAndCancel`、`downloadDeadProcessResume`、`downloadStallRetiresAndHealthyGrows`、`downloadPauseBeforeStart`、`downloadRefusedRangeReprobe`、`downloadShaMismatchExitCode2`、`downloadProxyErrorNoDirect`、`downloadManagerQueueAndStates`、`storeDownloadRecords`；Fake HTTP 服务器移植自 Flower `fake_server.py`，覆盖 206/忽略 Range 200/半截断/416/慢滴流/请求记录）。
- **120MB 多流**：`docs/shots/m4-download-probe.json` —— `http://127.0.0.1:8791/big.bin`（125,829,120 B），`--streams 4 --sha256 55dbdf26…99dc` → exit 0，`sha256` 一致，`stats={peakStreams:2, additions:2, stalls:0}`，无 `.part*` 残留。
- **sha256 不符**：`docs/shots/m4-download-sha-mismatch.json` → exit 2，`error=sha256 mismatch`，文件保留在真名 `big.bin`，事件尾 `failed`（含 expected/actual）。
- **杀进程续传**：先 `timeout 3.5s` 杀 `--slow/big.bin` 运行（留下 `big.bin.<tag>.part` 31,588,352 B + `.part.json` spans `[[0,15594812],[15728640,31326208]]` + `.part.lock`）→ 同 URL 重跑 → `docs/shots/m4-download-resume.json`：`resumed.done=31981568`、exit 0、sha 一致、耗时 17.6s，完成后仅剩 `big.bin`（无 `.part/.part.json/.part.lock`）。
- **代理不可达不直连**：`docs/shots/m4-download-proxy-error.json` → `--proxy http://127.0.0.1:9` 打开 `http://probe.invalid/blob.bin` → exit 1，`error=probe failed: Connection refused`，输出目录为空。
- **小文件单流**：`docs/shots/m4-download-small.json`（1 MiB）→ exit 0，`peakStreams:1, additions:0`，不带 sidecar。
- **GUI 拦截（分段）**：`--download-test http://127.0.0.1:8791/dl.html`（页面 link `download` 指向 120MB，`--eval-file` 程序化点击）→ `docs/shots/m4-download-test.json`：`download-starting engine=segmented probeStatus=200 ranges=true size=125829120` → 27 条 progress → `done via=segmented sha256=55dbdf26…99dc`（与源一致）；`files` 125,829,120 B，`leftoverParts=[]`。
- **原生回退**：404 链接 `docs/shots/m4-download-native-fallback.json`（`engine=native probeStatus=404` → `failed via=native interruptReason=19`，无文件）；blob `docs/shots/m4-download-native-blob.json`（`engine=native` → `blob.txt` 10 B，sha `e997afd1…`，无 `.part`）。
- **下载历史跨重启**：GUI 拦截后 `browser.db downloads` 行保存；重新启动打开 `breezer://downloads` 显示 `big.bin 已完成 · 120.0 MB`（`docs/shots/m4-02-downloads.png`）。
- **UI**：`docs/shots/m4-01-settings.png`（设置页上部）、`docs/shots/m4-01-settings-download.png`（下载区：分段下载引擎开关、单任务流数上限 4 ±、并发下载任务 3 ±）、`docs/shots/m4-02-downloads.png`（下载页历史行 + 打开所在文件夹）。

### 9.3 已知限制

- 下载页的暂停/继续/取消/重试按钮已接线并有 manager/engine 级单测，但本轮未在真实窗口里逐个点击截图验证（GUI 验证覆盖了 启动→拦截→进度→完成→历史持久化）。
- 完成/失败的系统 Toast（UIUX §4.10）未做；下载页每行「移除记录（不删文件）」未做（整页「清除已完成」已实现并同步清 downloads 表）。
- 历史 paused 行点「继续」按 URL 重新入队并依赖 `.part.json` 身份校验接续；若服务器已变更长度/无 Range，会从单流重下（符合设计）。
- 代理仅支持 HTTP（`ProxySettings`），SOCKS5 不提供；浏览器下载的 Referer/UA/Cookie 取自事件当时状态，不持久化 Cookie。
- 原生回退（blob/data/登录页/4xx）不跨次续传（WebView2 原生语义），且 404 失败的 `.part` 由 WebView2 自行清理，页面无该文件时目录保持干净（实测）。

### 9.4 M4 踩过的坑

1. **Range 响应校验必须按「本次请求起点」**：重试/续传后流的 `at` 已不是分片起点（frontier），拿 `leaseStart` 拼 `Content-Range` 前缀会把正常 206 误判为“server ignored the range”。用 `st->at`（meta 到达时 == 请求起点）。
2. **`readyRead` 只读一个 chunk 会丢尾部**：Qt 把所有已收字节一次性交给 `bytesAvailable()`，读 256KiB 后若没有新数据不会再触发 `readyRead`，导致单流 commit 报 `download ended early: 2140009 of 4194304`。`onStreamReadyRead` 内循环读到 `bytesAvailable()==0`（或到 lease 尾）。
3. **下载期间必须节流写条子**：`Landing::persist` 原先只在暂停/失败调用，进程被杀后没有任何 `PartRecord` 可接管；在 `onStreamReadyRead` 末尾加 `persist(false)`（`Landing` 内部 2s 节流）后杀进程续传成立。
4. **commit 后仍有迟到 persist 把 `.part.json` 写回来**：`Landing::persist` 增加 `m_done` 守卫；同理 `notePool/maybeProgress` 在 `m_running=false` 后不再发进度（否则完成事件后会冒出 `streams=0` 的 progress，UI 可能把 done 行改回 active，Shell 侧也加了「完成态不被 active 进度复活」守卫）。
5. **`QString()` 绑进 `TEXT NOT NULL` 是 NULL**：`recordDownload` 的 `error` 默认空 QString 在 SQLite 触发 NOT NULL 约束，insert 静默失败（测试 `rows.size()==0`）；绑定前 `error.isNull() ? "" : error`。
6. **Fake HTTP 服务器响应 `Connection: close` 时仍要发完字节**：`sock->write(out + body); flush(); disconnectFromHost()` 对小负载 OK；慢滴流用 `QTimer` 分块并在 socket 销毁时自动停。
7. **下载测试的「起始字节」断言**：探测阶段 HEAD 合作时不发 GET peek（只有 HEAD），所以续传后 `rangeStarts()` 首项直接是 frontier，可精确断言 `after.first() == frontier`；要杀进程复现需保证 pause 前沿 > 首个分片中点（否则首个分片 Range 校验 + 池请求会多要一次，`fetched < size` 不成立）。

## 10. M5 数据与诊断实现与验证（2026-12-25）

### 10.1 已实现

- **历史**：`history(url PK, title, visit_count, first_visit, last_visit)` 表 + 索引（`BrowserStore::addHistoryVisit/history/removeHistory/clearHistory/historyCount/trimHistory`）。`NavigationCompleted` 成功且非内部页（http/https/file）时 upsert（空标题不覆盖旧标题，`visit_count+1`），按 `history.maxItems`（默认 5000）裁剪。`breezer://history` QML 页（`HistoryPage.qml`）：搜索框过滤、按天分组（今天/昨天/YYYY-MM-DD）、行（favicon/标题/主机+访问次数/时间/悬停删除）、点击当前标签打开、中键新标签、清空历史二次确认 overlay。
- **书签管理页**：`breezer://bookmarks`（`BookmarksPage.qml`）：全部书签（含文件夹名 chip）、搜索、悬停编辑/删除、点击打开/中键新标签、右上「添加书签」；编辑/新建复用 `bookmarkDialog`（新增 `openBookmarkEditor(id)`/`newBookmark()`，编辑时标题/URL/文件夹预填；`Ctrl+D` 仍按当前页打开）。收藏栏/文件夹逻辑不变。
- **omnibox 本地建议**：`ShellController::omniboxSuggestions(text)` + `Omnibox::historyFrecency/omniboxTextMatches`（visit_count × 最近衰减：<1d 1.0 / <7d 0.7 / <30d 0.4 / 更早 0.15）；有输入：首行搜索/访问 + 标签页≤3 + 书签≤2 + 历史≤5（frecency 排序，按 URL 去重）；空输入：最近关闭≤3 + 历史前 6。**独立非聚焦 tool 窗口** `omniboxPopup`（`Qt.Tool | FramelessWindowHint | WindowDoesNotAcceptFocus | WindowStaysOnTopHint`，`omnibox.mapToGlobal` 定位，宽 max(omnibox,420)≤640、高≤420）；键盘 ↑↓ 循环、Enter 当前、Alt+Enter 新标签、Tab 补全并保持焦点、Esc 关闭并还焦点；点击行同 Enter；150ms 防抖。
- **favicon 抓取**：`WebView2Engine` 挂 `ICoreWebView2_15::add_FaviconChanged` + `GetFavicon(PNG)`，`IStream` 读成 `data:image/png;base64,…` 经 `BrowserEngine::faviconChanged` 发出；`ShellController` 写到 `Tab.favicon` 并按 host 缓存（历史/书签/常用站点行共享），`FaviconBadge.qml` 有图显示图、无图回退首字母色块（标签条 16、历史/书签 20、常用站点 32）。
- **清浏览数据**：设置页「数据」→「清除浏览数据…」overlay 对话框（历史记录 / 缓存 / Cookie 与站点数据 / 下载记录，可勾选）→ `clearBrowsingData(...)`：历史清 `history` 表；下载记录只清已完成/失败/取消（不删文件）；WebView2 经 `WebView2Env::clearBrowsingData(flags)` 调 `ICoreWebView2Profile2::ClearBrowsingData`（profile 由首个 controller 捕获并保留到 env 状态）：history→`BROWSING_HISTORY`、cache→`DISK_CACHE|CACHE_STORAGE`、cookies→`COOKIES|ALL_DOM_STORAGE`；完成后状态条提示。
- **诊断页**：`breezer://diagnostics`（`DiagnosticsPage.qml`）：版本/WebView2/Qt/配置目录/UA 信息卡 + 编解码/MSE/Web API 两列 ✓/✗ 清单 + 缺 H.264/AAC 红条 + 运行自检/复制报告；`runDiagnostics()` 用当前引擎，若无则懒建隐藏 `m_diagEngine`，执行 `compatProbeScript()` 并把结果存 `m_diagResult`；`copyDiagnosticsReport()` 拼文本到剪贴板。
- **强调色 / 搜索引擎**：`config.ini` `accent`（20 色，默认 cobalt）+ `browser.searchEngine`（bing/baidu/google/duckduckgo）；设置页外观加 20 色圆点（选中外圈、实时生效）、浏览器加搜索引擎分段按钮。`qml/Expressive.qml` 在原 Tender 复制基础上追加 `accent/accentTable/accentColor/onAccentColor/customAccent` 并让 `primary/contentPrimary/primaryContainer/contentPrimaryContainer` 随 accent 派生（cobalt 保持原 M3 色值）；`BrowserWindow` 以 Binding 写入 `Expressive.accent`。**注意：`Expressive.qml` 自此有意偏离 Tender 原文件**，`qml/tender-ui.sha256` 已更新为本文件哈希；重跑 `sync-tender-ui.ps1` 会覆盖掉 accent 段，届时需重新应用本段或把同步脚本改为排除该文件。
- **站点权限管理**：设置页「站点权限」列出 `permissions` 表（origin · 权限名、当前允许/阻止），允许/阻止/移除（写 1/2/0）；`permissions` 表补 `updated_at`（旧库 `PRAGMA table_info` + `ALTER TABLE` 迁移）。
- **下载**：下载页每行新增「打开」（已完成，`openDownloadFile`）、已完成/失败/取消行「移除记录」（`removeDownloadRecord` 只删列表行与 downloads 记录，不删磁盘文件）；下载完成/失败触发右下角 `toastWindow`（独立 `Qt.Tool` 非聚焦窗口，420×64，标题+副标题+「打开所在文件夹」/「查看」+关闭；4s 自动消失，点击主体进下载页）。
- **新标签页 / 内部页导航**：新标签页显示历史常用站点（按 host 去重前 6，含 favicon；空历史显示 设置/历史/书签/下载 四入口）；`InternalNav.qml`（设置 · 历史 · 书签 · 下载 · 路由 · 诊断 chips）加入设置/历史/书签/下载/路由/诊断页；主菜单加历史/书签入口；`Ctrl+H` 开历史、`Ctrl+Shift+Delete` 开设置并弹清数据对话框（双通道 QML Shortcut + `processShortcut`，`handleVirtualKey` 补 `VK_DELETE`）。

### 10.2 新增 / 改动文件

```
新增: qml/InternalNav.qml  qml/FaviconBadge.qml
新增: qml/HistoryPage.qml  qml/BookmarksPage.qml  qml/DiagnosticsPage.qml
改动: src/core/BrowserStore.{h,cpp}      history 表/方法、permissions 列表+更新+迁移、removeDownloadRecord
改动: src/core/Omnibox.{h,cpp}          内部页 history/bookmarks/diagnostics、historyFrecency、omniboxTextMatches
改动: src/engine/BrowserEngine.h         faviconChanged 信号
改动: src/engine/WebView2Engine.{h,cpp}  ICoreWebView2_15 favicon 抓取、profile2 捕获、WebView2Env::clearBrowsingData
改动: src/shell/ShellController.{h,cpp}  M5 属性/方法/信号、建议、诊断、清数据、权限、toast、favicon 缓存
改动: qml/BrowserWindow.qml              omniboxPopup 独立窗口、toastWindow、页面 Loader、主菜单/快捷键、favicon 绑定、accent Binding
改动: qml/Expressive.qml                 accent 表与 primary 派生
改动: qml/SettingsPage.qml               强调色、搜索引擎、数据、站点权限、清数据对话框
改动: qml/DownloadsPage.qml              内部页导航、打开/移除记录
改动: qml/NewTabPage.qml                 常用站点/空历史入口
改动: qml/RoutingPage.qml                内部页导航
改动: CMakeLists.txt / tests/test_core.cpp (39 tests)
```

### 10.3 验证（2026-12-25，`dist/Breezer.exe` 最终构建复验）

- 构建：`cmake --build --preset windows-msvc-release --target Breezer BreezerTests --parallel 8`；部署 `dist/Breezer.exe`。
- 单测：`BreezerTests.exe -platform offscreen` → **39 passed, 0 failed**（新增 `storesHistoryVisits`、`storesPermissionListAndDownloadRemoval`、`omniboxSuggestionHelpers`，并扩展内部页映射断言；覆盖空标题不覆盖旧标题、trim、按 host/权限删除、frecency 单调性）。
- **历史落库**（隔离配置 `cfg2` + 本地 8801 站点，4 次启动访问 index/page2/index/page3）：`history` 三行，`index.html` `visit_count=2` 且 `first_visit < last_visit`，标题为页面 `<title>`（M5 Alpha/Gamma/Beta）。
- **截图**（`docs/shots/m5-*.png`）：`m5-01-history.png`（按天分组、访问 2 次、搜索框、清空按钮、内部页 chips）、`m5-02-bookmarks.png`（3 书签 + 文件夹 chip + 编辑/删除）、`m5-03-diagnostics.png`（版本/Qt 6.8.3/WebView2 159.0.4402.78/UA + 编解码/MSE 全 ✓）、`m5-04-settings.png`（20 色强调色 + 搜索引擎）、`m5-05-newtab.png`（常用站点）、`m5-12-toast.png`（`download (5).bin 下载完成` + 打开所在文件夹，420×64 logical）。
- **favicon**：带 `<link rel="icon" href="/fav.png">` 的页面加载后，标签条显示真实 16×16 图标（`m5-06-favicon-tab.png`），不再是首字母色块。
- **omnibox 建议**（`m5-07-omnibox.png`）：聚焦空输入弹历史（M5 Alpha/Gamma/Beta + 主机 + 底栏提示）；输入 `page2` 弹「搜索」行 + 书签「M5 Beta」；↓ 选中、Enter 打开 page2，弹窗关闭、标签标题/URL 切到 M5 Beta。
- **强调色**：设置页点粉色圆点 → 立即切到 pink（`m5-08-accent-pink.png`，tab 指示条/开关/链接同步），`config.ini` 落 `accent=pink`。
- **清浏览数据**：设置页「清除浏览数据…」对话框（`m5-09-clear-dialog.png`，4 项勾选）→ 清除 → 状态条「已清除浏览数据」、`history`/`downloads` 行归零、permissions 保留、WebView2 `ClearBrowsingData` 回调成功（非失败）。
- **站点权限**：设置页列出 `http://127.0.0.1:8801 · 摄像头 当前：允许`（`m5-10-settings-lower.png`）；点移除 → 行消失显示空态，`permissions` 表为空。
- **下载 Toast / 移除记录**：页面点 `download` 链接 → 1 MiB 分段下载完成，`download.bin` 落 scratch 下载目录、downloads 表 done，右下 toast 出现并 4s 自动消失（`m5-12-toast.png`）；下载页显示 打开 / 打开所在文件夹 / 移除记录（`m5-11-downloads.png`）；点移除记录 → 列表 5→4 行、downloads 表 5→4 行，磁盘 5 个文件全部保留。

### 10.4 M5 踩过的坑

1. **omnibox 下拉不能画在主窗口里**：WebView2 子 HWND 位于 QML 合成面之上，主窗口内 overlay 在内容区会被网页盖住（实测只露出书签栏那一截）。必须做成独立非聚焦 `Window`（`Qt.Tool | WindowDoesNotAcceptFocus | WindowStaysOnTopHint`）并用 `omnibox.mapToGlobal(0, omnibox.height + 6)` 定位；这样键盘焦点仍留在主窗口 omniboxInput，↑↓/Enter/Tab/Esc 才不会被弹窗抢走。
2. **favicon 只对有合法图标的站点出现**：`FaviconChanged` 仅在 Chromium 成功解码图标后触发；测试用的手写 base64 PNG 是坏文件（PIL `broken data stream`），浏览器能 GET 但图标为空，表现为“事件不走”——先 `Image.open(...).load()` 验证素材。
3. **history 的 `title` 是 NOT NULL**：`addHistoryVisit` 传空 `QString()` 绑成 NULL，`excluded.title` 在 `CASE` 里判空不报错但 `INSERT` 会因该行 NOT NULL 失败（整个 upsert 静默不执行、visit_count 不增）；绑定前转成非 null 空串。
4. **旧库 `permissions` 无 `updated_at`**：`CREATE TABLE IF NOT EXISTS` 不会补列；在 `open()` 里查 `PRAGMA table_info`，缺列时 `ALTER TABLE ADD COLUMN`。
5. **`onDownloadEvent` 的 done 分支要等事件到达再弹 toast**：实测分段 1 MiB 下载约在点击后 ~0.5–1s 完成；用短固定等待截不到 toast，需轮询窗口列表找 360/420×64 的独立 `Breezer` tool 窗再截图。
6. **真机点击/滚动的测试驱动**：`computer` 工具对含 Chromium 子窗口的顶层窗会在背景路由拒绝 click/drag/wheel/chord（提示 renderer 只吃系统输入队列），且 `takeover` 被 Windows 拒绝；用自写 PowerShell P/Invoke（`AttachThreadInput` 前后台线程 → `SetForegroundWindow` + `SetWindowPos(HWND_TOPMOST)` → **先 `SetProcessDPIAware()`** → `SetCursorPos`/`mouse_event`/`keybd_event`）才能命中网页与 QML。非 DPI-aware 进程的 `SetCursorPos(318,466)` 会被虚拟化到物理 (477,699)，点空链接。

### 10.5 已知限制

- 历史页/书签页/新标签页的 favicon 来自本次进程 favicon 缓存（按 host），冷启动时尚未访问过的站点回退首字母色块；favicon 不落库。
- omnibox 建议仅本地（标签/书签/历史/最近关闭），无远程搜索建议（按 SPEC v1）；输入 URL 时会显示「搜索/访问」首行，按 Enter 默认走首行（搜索或访问由 `normalizeOmniboxInput` 决定），选历史/书签需 ↓ 或点击。
- Toast 同时只显示最近一条（未做多条堆叠/悬停暂停计时）；`browser.confirmCloseWithDownloads` 未接（Qt 6 `QQuickWindow::closing` 不可取消，需另做关闭拦截）。
- 清除浏览数据不清理 WebView2 自动填充/密码/WebAuthn 等其它 profile 数据（仅 history/cache/cookies/站点数据）；清 Cookie 后已打开页面不会即时刷新登录态。
- 权限管理是 Breezer 自身 `permissions` 表（实际 WebView2 设置仍由每次 `PermissionRequested` 查表决定），未写回 WebView2 profile 默认权限。
- 历史页搜索/书签页搜索为前端过滤（最多取最近 500 条历史）；`history.maxItems` 未在设置页暴露（仅 config.ini）。
- `qml/Expressive.qml` 已偏离 Tender 源；`tools/sync-tender-ui.ps1` 已改为检测 `Breezer accent extension` 标记并保留本地文件（`-Force` 才覆盖），manifest 记本地哈希。

## 11. M6 默认浏览器与发布 + M5 余项实现与验证（2026-12-25）

### 11.1 已实现

- **默认浏览器注册与检测**（`src/core/DefaultBrowser.{h,cpp}`，HKCU only，幂等，从不改 UserChoice）：
  - ProgID：`Breezer.URL`（`URL Protocol` 空值、`DefaultIcon=<exe>,0`、`shell\open\command="<exe>" --open-url "%1"`）与 `Breezer.html`（`"<exe>" --open "%1"`）。
  - `HKCU\Software\Breezer\Capabilities`（ApplicationName/Description/Icon、`URLAssociations\http|https=Breezer.URL`、可选 `FileAssociations\.html|.htm=Breezer.html`）+ `RegisteredApplications` 的 `Breezer` 项。
  - 默认检测读 `UrlAssociations\http|https\UserChoice\ProgId`（与 `Breezer.URL` 比对）；`.html/.htm` 读 `FileExts\.html\UserChoice\ProgId` 仅用于探测展示。
  - 「设为默认…」打开 `ms-settings:defaultapps?registeredAppUser=Breezer`（失败退 `ms-settings:defaultapps`），不在程序内强写 `UserChoice`。
  - `--assoc-probe <file>`（只读 JSON）、`--register-assoc`（写入后输出 JSON）、`--uninstall-cleanup [--purge]`（删自建键/值，绝不删除用户 UserChoice；`--purge` 额外删配置目录）。
  - 常规启动（仅默认配置目录、非探针、非子窗口）幂等补齐缺失/不匹配的能力键；`--config-dir` / `BREEZER_CONFIG_DIR` 的隔离配置不碰注册表。
- **单实例与转发**（`src/main.cpp` + `ShellController::handleSecondInstance`）：
  - `QLocalServer` 名字：默认配置 `Breezer.SingleInstance`；显式配置目录用 `Breezer.SingleInstance.<sha1(configDir)前10位>`（scratch/测试不并入真实实例）。
  - 消息：`open-url:<url>`、`new-tab:<url>`、`new-window:<url>`、`open:<path>`、`settings`、`activate`；URL 只接受 http/https/breezer（`javascript:`/`file:`/控制字符一律拒绝）；`open` 校验路径存在；无参启动发 `activate`；探针/`--allow-multiple` 跳过单实例。
  - `open-url` 转发到已有实例开新标签；`new-window` 开新窗口（同进程）；`settings` 打开设置页；`activate` 恢复最小化/置前（发送端 `AllowSetForegroundWindow`）。
  - 转发失败（显式请求但无法构造合法消息/路径不存在）按启动新实例处理。
- **AUMID 与图标**：
  - `SetCurrentProcessExplicitAppUserModelID(L"Breezer")`；`QGuiApplication::setWindowIcon` + 主窗 `setIcon` 使用 `:/icons/breezer.ico`。
  - `assets/breezer.ico`（9 档 16–256，手写 DIB + AND 掩码；2026-12-26 已改为蓝色圆角渐变方块 + 白色三叶清风旋涡、无字母；后续用户又要求改为绿色树叶主题，见 §12.9）与 `assets/breezer.rc`（`1 ICON`）；CMake 启用 `RC` 并 `qt_add_resources` 打进 Qt 资源。
- **设置页**：新增「默认浏览器」卡片（当前是否默认、设为默认按钮、接管 `.html/.htm` 开关、说明文案）与「关闭前确认进行中的下载」开关；「数据」区新增历史记录条数上限（−/+ 500，100–100000，立即裁剪）。
- **安装脚本**：`tools/install.ps1`（照 Tender 模式：固定 `%LOCALAPPDATA%\Programs\Breezer`、停目标路径实例、复制、SHA256 校验、启动；`-Check` / `-NoStart` / `-Source` / `-Target`）。
- **关闭确认**（`browser.confirmCloseWithDownloads`，默认开）：原生 `WM_CLOSE` 事件过滤器拦截主窗关闭 → 有 active/queued/probing 下载且开关开时弹独立 `closeConfirmDialog` 窗口；「仍要关闭」→ 先同步暂停所有下载（`DownloadManager::pauseAll()` + 最多 500ms `processEvents` 等 abort 回调落 sidecar/写 DB paused）→ 关闭窗口；正常无下载关闭直接关；探针 `--quit-after` 不弹。
- **Toast 多队列 + 悬停暂停**：`m_toastQueue` 顺序展示（每条 4s，关闭/超时后自动展示下一条）；`HoverHandler` 覆盖整卡（含操作/关闭按钮）悬停暂停计时，离开后按剩余时间续跑。
- **favicon 落库**：`favicons(host PK, data, updated_at)` 表；`faviconChanged` 写入（上限 64KB）；启动加载 500 条供历史/书签/新标签页复用；清浏览数据（history 或 cookies）一并清 favicons。
- **`tools/sync-tender-ui.ps1`**：检测 `Expressive.qml` 本地 accent 扩展标记后保留本地文件（`-Force` 覆盖），manifest 写本地哈希。

### 11.2 新增 / 改动文件

```
新增: src/core/DefaultBrowser.{h,cpp}   HKCU 能力注册/默认检测/probe/unregister + 单实例消息解析/格式化/服务器名
新增: assets/breezer.ico  assets/breezer.rc
新增: tools/install.ps1
改动: src/main.cpp                      0.2.0；AUMID/图标；--new-window/--settings/--assoc-probe/--register-assoc/--uninstall-cleanup/--purge/--allow-multiple；单实例 server/forward
改动: src/core/BrowserStore.{h,cpp}     favicons 表 + setFavicon/favicons/clearFavicons
改动: src/core/download/DownloadManager.{h,cpp}  pauseAll()；析构改为 pause（保留 .part），不再 cancel 删除
改动: src/shell/ShellController.{h,cpp} 默认浏览器状态/设置/单实例处理/激活；WM_CLOSE 过滤器 + 关闭确认 + pauseDownloadsForExit；toast 队列/悬停；历史上限；favicon 持久化；M6 属性
改动: qml/SettingsPage.qml              默认浏览器卡片、关闭确认开关、历史条数上限
改动: qml/BrowserWindow.qml             closeConfirmDialog 窗口；toast HoverHandler
改动: qml/Expressive.qml                accent 扩展标记注释
改动: CMakeLists.txt                    RC/资源/DefaultBrowser/0.2.0/测试链接 shell32 advapi32
改动: tools/sync-tender-ui.ps1          保留本地 Expressive；qml/tender-ui.sha256 更新
改动: tests/test_core.cpp               42 tests（+storesFavicons、defaultBrowserRegistrationAndProbe、secondInstanceMessages）
```

### 11.3 验证（2026-12-25，`dist/Breezer.exe` 已更新，SHA256 与 build/install 一致）

- 构建：`cmake --build --preset windows-msvc-release --target Breezer BreezerTests --parallel 8`；`tools/package.ps1` → `dist/`。
- 单测：`BreezerTests.exe -platform offscreen` → **42 passed, 0 failed**（新增 favicons 表；DefaultBrowser 注册/命令匹配/`.html` 开关/默认检测/清理不碰 UserChoice；单实例消息白名单/解析/分档服务器名）。
- `--assoc-probe` / `--register-assoc` / `--uninstall-cleanup`：`docs/shots/m6-assoc-before.json`（未注册、default=http/https=MSEdgeHTM）→ register（urlProgIdExists/urlCommandMatches/capabilities/registeredApp 全 true）→ cleanup（自建键清零，UserChoice 仍 MSEdgeHTM）。`.html` 开关：config 置 `assoc.takeoverHtml=true` → register 后 `htmlAssociationDeclared=true`、`Classes\.html\OpenWithProgids` 有 `Breezer.html`、`FileAssociations\.html/.htm` 写入；cleanup 后移除，`.html\UserChoice` 仍 MSEdgeHTM。
- 单实例（隔离配置 `cfg-si`）：实例 A 打开 `index.html`（4s 后标题 SI Alpha）；实例 B `--open-url page2.html` 6ms 返回、A 单进程且 `session.json` 两标签（SI Alpha 标题 + SI Beta）；`--settings` 91ms 返回；`--new-window page2.html` 116ms 返回，同 PID，`session.json` 两个窗口。
- 图标：PE 资源解析（RT_GROUP_ICON/RT_ICON）→ 9 档 DIB 全部满足 `40 + s*4*s + ((s+31)//32*4)*s`，9/9 含 AND 掩码；解码 256 存 `docs/shots/m6-06-icon-256.png`（视觉为 cobalt 圆角方块 + 白地球）。
- 安装与干净目录：`tools/install.ps1 -Target C:/tmp/scratch/tb-m6/install-target -NoStart` → build/dist/installed SHA256 相同；从安装目录启动 `--version` = `Breezer 0.2.0`、`--help` 68 行；安装目录起 GUI 抓设置页 `docs/shots/m6-08-installed-settings.png`；`--quit-after` 退出码 0；窗口 `WM_GETICON` (big/small) 非空、标题「新标签页 — Breezer」。
- 设置页：`docs/shots/m6-01-settings.png`（顶部）、`docs/shots/m6-02-default-browser.png`（滚轮下翻后：当前不是默认浏览器 / 设为默认… / 接管 .html / .htm 开关 / 关闭前确认进行中的下载开关）。
- 关闭确认 + 优雅暂停（`confirmCloseWithDownloads=true`，慢速 Range 服务器 40MB）：点击下载 → 4.39MB part + sidecar + lock → `WM_CLOSE` → 进程存活、弹独立 630×240 物理（420×160 逻辑）「有下载正在进行」对话框（`docs/shots/m6-03-close-confirm.png`）→ 点「仍要关闭」→ 进程退出、`.part` 17MB + `slow.bin.part.json`（spans 两段）保留、`browser.db` downloads 行 `state=paused`、received=16,973,824。
- Toast 队列 + 悬停暂停（两下载 a1/a2 依次点）：第一条 `a1.bin 下载完成`（`docs/shots/m6-04-toast-hover.png`：光标停在「打开所在文件夹」按钮上 4.7s 仍是 a1）；移开后第一条按剩余时间到期，第二条 `a2.bin 下载完成` 接续（`docs/shots/m6-05-toast-queue2.png`），再 4s 消失。
- favicon 落库：访问带 `/fav.png` 的页后 `browser.db favicons` 行 `('127.0.0.1', 826, 'data:image/png;base64,iVBORw0K')`；重启打开 `breezer://history` 两行均显示真实图标（`docs/shots/m6-07-history-favicon.png`）。
- 真机窗口/安装/单实例/关闭确认/Toast 测试全部在隔离 `--config-dir` 下进行；注册表验证后已 cleanup，用户当前默认浏览器未改动（仍 MSEdgeHTM）。

### 11.4 M6 踩过的坑

1. **`UserChoiceLatest` 哈希加速路径未启用**：用 Tender 的 `UserChoiceLatestHash` 对现有 `https`/`http` `UserChoiceLatest`（`8t+J6ILY8Eg=` / `usmNk9P7bTs=`）尝试 assoc=`https`/`http` + 三种 salt 排列均不匹配（URL 协议的 canonical 输入/键位与 FileExts 不同）；按 SPEC「先 probe 验证再决定」的规则，**只保留 Settings 深链主路径**，不写 UserChoice。
2. **WM_CLOSE 不能在 `QQuickWindow::closing` 取消**：Qt 6 opening/closing 只是通知；用 `QAbstractNativeEventFilter` 拦主窗 `WM_CLOSE`（`closeConfirmed()` 时放行，否则排队调用 `handleCloseRequested` 并消费）；只有主窗 hwnd 被拦，弹窗/浮层正常关闭。`--quit-after` 直接放行，避免探针弹窗。
3. **下载管理器析构会 `cancel()` 删掉 `.part`**：原 `~DownloadManager` 对每个 job `task->cancel()`，正常关窗（而非强杀）时 sidecar/part 被清空；改为 active/queued 先 `pause()`（同步 persist 条子）再 `delete`，paused/failed-with-part 不动。
4. **abort 是异步的**：`pause()` 在活连接上只 abort reply，`finishStop()` 要等事件循环回调；直接关窗会来不及写 sidecar/paused。`pauseDownloadsForExit()`（仅最后一个窗口）里 `pauseAll()` 后最多 500ms `processEvents` + 10ms sleep 等到 `!hasActive()`。
5. **Toast 悬停被操作按钮吃掉**：父 `MouseArea` 的 hover 在光标移到子按钮（自带 `hoverEnabled` 的 `MouseArea`）时变成 exit，导致计时恢复；改用根 `Rectangle` 上的 `HoverHandler`（跨子项持续跟踪），操作按钮悬停也暂停。
6. **无控制台 GUI 应用的 `--version` 输出**：PowerShell `& exe --version` 不等待 GUI 子系统进程、拿不到输出；要 `& exe --version | Out-String`（管道才等待并捕获 stdout）。
7. **单实例键按配置目录分档**：固定键会让 scratch 验证并入用户真实实例、或让并行测试互抢；默认配置才用固定名，显式配置用哈希后缀。
8. **图标必须 DIB 条目 + AND 掩码**：Pillow 直接写 ico / PNG 条目嵌 exe 有历史花屏风险；用 Pillow 只做 resize，手写 40B BITMAPINFOHEADER + bottom-up BGRA + 全零 AND 掩码，再用纯 Python PE 资源解析逐档校验。

### 11.5 已知限制

- 默认浏览器切换仍需用户在 Windows 设置页确认（未启用/未验证 UserChoiceLatest 哈希写入）；程序内不会静默改用户默认。
- 单实例转发 URL 仅接受 http/https/breezer（`file:` 走本地静态服务需 `--open` 路径，转发时校验存在）；显式 `--config-dir` 与默认实例互相隔离。
- `--uninstall-cleanup` 不删除用户 `UserChoice` 与 `%APPDATA%`（除非 `--purge`）；不自动删除安装目录（需用户/安装器删）。
- 关闭确认只统计 segmented 的 active/queued/probing；原生回退下载（blob/4xx）不参与确认。
- Toast 同时只显示一条（队列按到达顺序，无堆叠）；悬停暂停只在桌面指针悬停时生效。
- favicon 仅缓存最近 500 个 host，最大 64KB/条；清 cookies 或历史会同时清 favicon。
- Service Worker 应答仍绕过路由（M0/M3 限制不变）。

---

## 12. 下一轮需求（2026-12-26 用户提出，尚未实现）

> 用户要求先记入 handoff，本轮不实现。以下按提出顺序整理，含现状、涉及文件、风险/验收提示；截图存 `docs/shots/handoff-next-*.png`。

### 12.1 收藏夹横栏改为“靠近时弹出”

- 现状：书签栏常驻占 34px（`BrowserWindow.qml` 的 `bookmarkBarHeight`，计入 `chromeHeight`）；显示条件 `browser.bookmarksBarVisible`（设置里的“显示书签栏”只控制是否显示）。
- 目标：默认不占布局高度；鼠标靠近窗口顶部/工具栏下沿时自动弹出（覆盖层或临时占位），移开后延迟收起；保留设置开关语义。
- 待定：触发区厚度（热区不抢标签/工具栏）、延迟/动画时长、是否允许固定展开、弹出时是否挤压 WebView2 或悬浮覆盖、与 12.2 高度压缩的联动。
- 落点：`qml/BrowserWindow.qml`（`chromeHeight`、`bookmarkBar`、`contentArea`/`reportGeometry`）、`qml/WindowShell.qml`（顶部 grip 5px 不能抢触发）、`docs/UIUX.md` §4.4。

### 12.2 进一步缩小标签 + 导航栏高度（“刘海太厚重”）

- 现状：逻辑高度 `tabStrip 44 + toolbar 52 = 96`；标签高 36、新旧窗口控制 36×32、`NavButton`/omnibox 高 40。
- 目标：进一步降低顶部 chrome 总高度（具体数值待用户拍定），更轻薄的顶部栏。
- 必须同步：`tabStripHeight`/`toolbarHeight`/`chromeHeight`、`tabList` 高度（36 + topMargin 4）与标签内容垂直对齐、`NavButton`/omnibox/右侧按钮高度、`findBar`/`bookmarkBar` 出现位置、`contentArea` 与 WebView2 bounds、WindowShell 顶部 5px resize grip、`winControls` 命中区、150% DPI 实机验证。
- 落点：`qml/BrowserWindow.qml`、`qml/WindowShell.qml`、`docs/UIUX.md` §3.1/§4.1/§4.2。

### 12.3 密码管理器现状与 Edge Cookie 导入

- 现状：**无密码管理器**（`BrowserStore` 无 passwords 表，设置页无密码库，旧 SPEC v1 明确不做自研密码库；WebView2 默认表单自动填充行为未做产品化封装）。**无 cookie 导入功能**。
- Cookie 现状：WebView2 使用独立 user data dir（默认 `%APPDATA%\Breezer\WebView2`，`--config-dir` 时为 `<configDir>/WebView2`），与 Edge profile 不共享；`WebView2Engine` 已有 `ICoreWebView2CookieManager` 使用（下载/探测路径取 `GetCookies`，见 `src/engine/WebView2Engine.cpp` 约 1256–1306 行），但无导入/导出 UI。
- Edge cookie 位置参考：`%LOCALAPPDATA%\Microsoft\Edge\User Data\<profile>\Network\Cookies`（SQLite）；值通常受 Windows DPAPI 保护，新版 Chromium/Edge 还会用 App-Bound Encryption（跨应用解密困难）。需要先做 spike 验证本机 Edge 版本能否读出/解密、以及注入 WebView2（`ICoreWebView2CookieManager::AddOrUpdateCookie`，注意 HttpOnly/SameSite/expires/domain/path/secure）是否可行；若不可行给出替代方案（从 Edge 导出 cookies.txt/Netscape 格式导入、切换为共享/接管 Edge profile 的风险、或用户手动登录一次后由 Breezer 自身持久化）。
- 密码库需求可能推翻旧决定，需用户确认范围（主密码/DPAPI/Windows Credential Manager、保存/填充/生成、自动填充集成方式——WebView2 无直接密码库 API，可能需 DOM/CDP 注入或拦截表单、导入 Edge 密码）。
- 落点：`src/core/BrowserStore.*`、`src/engine/WebView2Engine.*`、`src/shell/ShellController.*`、`qml/SettingsPage.qml`、`docs/SPEC.md`。

### 12.4 新标签页“常用站点”悬停右上角删除按钮 + 事件穿透

- 现状：`NewTabPage.qml` 的 top sites tile 只有整块 `MouseArea` 单击打开，无删除入口；数据来源 `browser.topSites`（`ShellController::topSites()`，来自 history）。
- 目标：鼠标悬停 tile 时右上角出现删除按钮；点击删除该常用站点；必须阻止事件穿透（点删除按钮不能同时打开网站），注意 hover 状态在子按钮上的保持（参考 Toast 的 `HoverHandler`/父子 `MouseArea` 层级问题）、键盘可达、删除语义（从 history 移除还是仅隐藏 topSite）与撤销/二次确认。
- 落点：`qml/NewTabPage.qml` tile；可复用 `BrowserStore::removeHistory` / `ShellController::removeHistory`（已有），并同步 `historyStoreChanged`/topSites 刷新。

### 12.5 新标签页底部快捷 chips 未居中（`docs/shots/handoff-next-01-chips.png`）

- 现状：`NewTabPage.qml` 的 `QuickChip`（设置/历史/书签/下载）高 32，内部 `Row` 用 `anchors.centerIn: parent`，但文字视觉未居中（截图：历史/书签/下载文字整体偏上且与图标组不居中）。
- 目标：图标 + 文字作为整体在按钮内水平/垂直居中；核对中文字体 fallback（Segoe UI + 系统中文）基线、`Row` 高度/verticalAlignment、implicit 宽度与 padding；同款 chips/按钮一并检查。
- 落点：`qml/NewTabPage.qml` `QuickChip`（及相似组件）。

### 12.6 Win+方向键无响应 + 原生候选框找不到 Breezer（`docs/shots/handoff-next-02-snap-candidates.png`）

- 现状：鼠标拖边/顶边由自研 `WindowSnapDrag` + `WindowShell` 处理（贴靠预览/半屏/四角/顶边最大已实现）；**没有 Win+Left/Right/Up/Down 响应**；窗口未加入原生 Snappable 样式，Win+方向键的原生候选框（Snap Assist/Snap Layouts，截图里 Tender、Edge、omp 都在、Breezer 不在）找不到 Breezer。
- 参考 Tender：`enableNativeSnapStyles`（补 `WS_THICKFRAME | WS_MAXIMIZEBOX | WS_MINIMIZEBOX | WS_SYSMENU`，`WM_NCCALCSIZE` 返回 0 吞掉原生 frame）；`HotkeyHook` 拦截 Win+方向键调 `snapWindow`；自研 SnapAssist/预览窗。Breezer 目前无全局热键钩子（SPEC 原则之一是不抢 Tender 的 Win/Alt 钩子，需重新确认）。
- 目标：让 Win+方向键可用（优先原生 snappable + 必要时钩子），并让 Windows 原生贴靠候选/Snap Assist 能识别 Breezer；与 `WindowShell.maximized/snapped/normalGeometry`、自研 `WindowSnapDrag` 状态机一致；不影响普通键盘输入/系统快捷键。
- 落点：`src/shell/ShellController.cpp`（原生窗口样式/WM_NCCALCSIZE/可选热键钩子）、`qml/WindowShell.qml`、`qml/WindowSnapDrag.qml`。

### 12.7 窗口打开/关闭渐显渐隐（并沉淀进 WindowShell）

- 现状：`WindowShell` 只有 maximize/restore/snap 的 120ms 几何动画；无 open/close/minimize 渐显/渐隐/scale 动画（Tender FileWindow 有 280ms open、180ms close、160ms minimize 的 opacity+scale 0.97→1）。
- 目标：把打开、关闭、最小化、还原纳入统一 `WindowShell`，Breezer 继承即得；可能还包含菜单/弹窗淡入。
- 关键约束：WebView2 是原生子 HWND，QML `surface.opacity` 无法淡出 WebView2 内容。需决定实现路线：整窗 DWM/`SetLayeredWindowAttributes` 透明度、关闭/最小化前隐藏或截图覆盖 WebView2、或只淡出 chrome（体验不完整）；并联动关闭确认（WM_CLOSE 过滤器拦截时不能提前淡出/销毁）、`--quit-after`/探针跳过动画。
- 落点：`qml/WindowShell.qml` + `src/shell/ShellController.cpp`。

### 12.8 收藏夹文件夹支持嵌套，形成横向树状结构

- 现状：`BrowserStore` 的 `bookmark_folders(id, name, position, created_at)` **无 `parent_id`**；`folders()`/`bookmarksInFolder()` 均为单层；书签栏弹窗为单列 280px `ListView`；书签编辑对话框“保存到”只列扁平文件夹。
- 目标：文件夹内可再建文件夹，横向多列级联/树状展开（类似 Tender 子菜单或横向树），支持展开子层、重命名、移动/拖放、删除（含子项策略）、防循环、深度限制、溢出/边界处理。
- 需要 DB migration：`bookmark_folders` 增加 `parent_id INTEGER NOT NULL DEFAULT 0`（幂等 ALTER），旧库兼容；`folders()` 树化/`bookmarksInFolder` 层级；相关 CMake/测试。
- 落点：`src/core/BrowserStore.{h,cpp}`、`src/shell/ShellController.{h,cpp}`、`qml/BrowserWindow.qml`（bookmarkBar/folderMenu/bookmarkDialog）、`docs/UIUX.md`。

### 12.9 图标重新设计：主题绿树叶 + 微风（可适当利用现成 emoji）

- 现状：当前 `assets/breezer.ico` 为蓝色渐变圆角方块 + 白色三叶清风旋涡（无字母，9 档 DIB+AND，已 PE 校验）。
- 目标：改为绿色主题（与 Breezer/Expressive 主题色绿色协调），以**树叶**体现微风，可适当利用现成 emoji（如 🍃/🌿/🍃 等）作为素材参考/底稿；最终需 16px 仍清晰、无字母；仍按 9 档手写 DIB+AND ICO、PE 资源逐档校验，更新 `docs/shots/` 与 handoff 描述。
- 落点：`assets/breezer.ico`（+ 生成脚本放 scratch/工具）、`assets/breezer.rc`、`src/main.cpp`/`ShellController` 图标引用。

### 12.10 右键菜单增加“搜索选中内容” + 修边界显示不全（参考 Tender 桌面层）

- 现状：`WebView2Engine` 的 `ContextMenuRequested` 回调组装 info（`x`,`y`,`pageUri`,`linkUri`,`linkText`,`imageUri`,`hasSelection`,`editable` 等）并发 `contextMenuRequested` → `ShellController` 设置 `m_contextMenu{X,Y,Info,Visible}`；`BrowserWindow.qml` 的 `contextMenu` 是独立 `Qt.Popup` 窗口，`width: 260` 固定，`height: ctxCol.implicitHeight + 12`，`x/y` 直接用主窗原点 + 内容坐标，**靠近屏幕右边/下边会超出屏幕/被裁剪**。
- 目标：
  1. 有选区时菜单增加“搜索选中内容”：使用默认搜索引擎搜索（当前标签或新标签，需与 omnibox 搜索 URL 生成一致）。注意 `ContextMenuRequested` info 里目前没有 selectionText；需确认能否从事件参数/`ICoreWebView2ContextMenuRequestedEventArgs` 取，或通过 `ExecuteScript("window.getSelection().toString()")` 异步补充选区后弹菜单（需处理异步窗口/菜单已开）。
  2. 边界修复参考 Tender：`qml/components/FileMenu.qml`（独立 overlay 内卡片布局，按 `cardH/cardX/cardY` clamp 到屏幕可用区 + bottomInset，超长可滚动，子菜单延伸）；Breezer 需在独立 `Window` 或改 Tender 式桌面层时按实际宽度/高度/屏幕 `availableGeometry` clamp，并在高度变化/屏幕切换时重算；同时保留右键菜单的键盘上下/Enter/Esc 与点击外部关闭。
- 落点：`src/engine/WebView2Engine.cpp`（ContextMenuRequested info/选区）、`src/shell/ShellController.{h,cpp}`（context menu actions）、`qml/BrowserWindow.qml`（contextMenu 窗口位置/尺寸/滚动/选中搜索项）、`docs/UIUX.md` §4.6。

### 12.11 窗壳继续沉淀（统一基类）

- 已完成基础：`qml/WindowShell.qml`（圆角表面、8 向 resize grip、下角 overlay、最大化/还原/贴靠 120ms 几何动画、snap preview、DWM 无边框/无圆角状态、`normalGeometry`）、`qml/WindowSnapDrag.qml`（标题条拖拽/边缘贴靠预览/顶边最大化/从贴靠恢复）；`BrowserWindow` 以 `WindowShell` 为根（QML 继承组合）。
- 用户要求把 §12.6（Win 方向键/原生贴靠候选）和 §12.7（打开/关闭渐显渐隐）等继续沉淀进统一窗壳，而不是每个项目重写；后续可评估将 Tender 的 `FileWindow.qml` / `FeelWindow.qml` 迁移到同一 `WindowShell`（当前未改 Tender 仓，需协调）。

### 12.12 本轮之后的现状备忘（便于接手）

- 仓库：`C:\Users\37549\Desktop\Vibe Coding\useful\TenderBrowser\`（本地无 remote），HEAD `c53d5a25ac`；`dist/Breezer.exe` 已打包。
- 配置/缓存：`%APPDATA%\Breezer\`（`browser.db` WAL、`config.ini`、`routing.json`、`session.json`、`WebView2/`）；`%APPDATA%\TenderBrowser\` 首次启动复制小文件迁移。
- 内部页 scheme：`breezer://`（兼容旧 `tenderbrowser://`）；QML 模块/URI `Breezer`、exe `Breezer.exe`、AUMID `Breezer`、单实例 `Breezer.SingleInstance`。
- 会话恢复：`session.json` 的 `clean` 字段已生效——正常关闭写 `clean=true` 不恢复；崩溃/强杀（周期保存 `clean=false`）启动恢复。
- 菜单/弹窗：全部 QQuickWindow 在 `WM_SHOWWINDOW` 统一去 `WS_BORDER/WS_DLGFRAME/WS_CAPTION` + DWM `DONOTROUND` + `BORDER_COLOR_NONE`；QML 弹窗加 `NoDropShadowWindowHint`。主菜单/文件夹菜单已支持再次点击收回与点空白关闭；omnibox/新标签搜索/网页点空白失焦已接 `chromeDismissRequested`/WebView2 GotFocus。
- 书签/右键/历史入口：`BrowserStore::bookmarks/folders/bookmarksInFolder`、`ShellController::topSites/removeHistory`、`WebView2Engine` ContextMenuRequested → `ShellController` context info。
- 验证基线（本轮已跑）：`BreezerTests` 42 passed；GUI 实测 4 边/4 角 resize、贴靠预览/最大化/还原、标签关闭与拖拽重排、菜单/文件夹切换、右键菜单无方角、新标签/omnibox 点空白失焦、强杀恢复/正常关闭不恢复；`docs/shots/` 有本轮截图（`handoff-next-*.png` 为下一轮需求截图）。

---

## 13. 2026-12-26 第二轮：§12 全部 + 追加需求（已实现并验证）

### 13.1 范围与结论

§12.1–§12.11 全部实现；追加需求的最终状态：

| 需求 | 状态 | 说明 |
|---|---|---|
| 12.1 书签栏靠近弹出 | ✅ | 默认不占布局高度；chrome 底部 14px 热区悬停展开，移开 380ms 收起；展开/收起带 160ms 高度+透明度动画；保留「显示书签栏」设置开关 |
| 12.2 压缩顶部 chrome | ✅ | `tabStrip 40 + toolbar 44 = 84`（原 44+52=96）；标签高 32、omnibox 34、NavButton 34、WinButton 32×28、查找条 40、书签栏 32 |
| 12.3 密码管理器 + Edge Cookie 导入 | ✅（见限制） | 详见 13.3；DPAPI 加密密码库、自动填充、手动/CSV/Edge v10 导入；Cookie 支持 Edge v10 与 Netscape cookies.txt 文件导入 |
| 12.4 常用站点悬停删除 | ✅ | 悬停 tile 右上角出现删除按钮（`HoverHandler` 防闪烁，删除按钮最后声明并 `accepted=true` 阻止穿透）；删除按 host 清 history，`removeTopSite`；实测不触发导航 |
| 12.5 新标签快捷 chips 居中 | ✅ | QuickChip 内 Row 固定高 18 + 文本垂直居中；截图确认 |
| 12.6 Win+方向键 + 原生 Snappable | ✅ | 主窗加 `WS_THICKFRAME|WS_MAXIMIZEBOX|WS_MINIMIZEBOX|WS_SYSMENU`，native filter 吞 `WM_NCCALCSIZE`（返回 0）；`WindowShell.syncGeometryState` 检测半屏几何回填 `snapped`；实测 Win+Left/Right/Down/Up 全部生效，样式位全真 |
| 12.7 打开/关闭/最小化渐显渐隐 | ✅ | 统一进 `WindowShell.qml`：`playOpenAnimation`/`playCloseAnimation`/`minimizeWindow`，用 `Window.opacity`（平台层，含 WebView2 子 HWND）180/160/140ms；关闭经 `requestCloseWithAnimation`→QML→`completeClose`（600ms 安全兜底）；最小化后恢复淡入；Windows 还原时 `wasMinimized` 触发 |
| 12.8 书签文件夹嵌套 + 横向树 | ✅ | `bookmark_folders.parent_id`（幂等 ALTER）；`addFolder(name,parentId)`/`renameFolder`/`moveFolder`（防环+深度≤5）/`removeFolder`（子树递归删）/`folderPath`；书签栏弹窗改为**点击逐层展开**的多列横向树（不做 hover 自动展开）；书签对话框缩进显示层级、新文件夹建在选中文件夹下；书签页「管理文件夹…」覆盖层支持新建/重命名/移动/两步确认删除 |
| 12.9 绿色树叶+微风图标 | ✅ | `assets/breezer.ico` 重绘：绿色渐变圆角方块 + 两片白/薄荷树叶（带叶脉）+ 三道微风弧线，9 档 16–256 DIB+AND；生成脚本在 `C:/Users/37549/Tools/breezer_icon_gen.py`；256 预览 `docs/shots/m7-icon-256.png` |
| 12.10 右键搜索选中 + 菜单边界 | ✅ | 右键菜单新增「搜索选中内容」（`ContextMenuTarget::get_SelectionText` 已有 selectedText；调用 `tb::searchUrl` 与 omnibox 同源）和「填充已保存的密码」；菜单按 `screenAvailableGeometry` clamp x/y、最大高度限制 + Flickable 滚动、↑↓/Enter/Esc 键盘选择；`imageLinkCandidate` 增加「另存到…」 |
| 12.11 窗壳沉淀 | ✅ | 开/关/最小化淡入淡出、原生 snap 样式、`PopFade` 弹层动画均在 Breezer 侧沉淀（Tender 仓未改）。2026-12-26 补齐：`WindowShell.minimizeWindow()` 现在对最大化/贴靠窗口同样淡出（原条件 `visibility !== Window.Windowed` 会跳过最大化窗口）；`WindowShell.snapWindow("down")` 改走 `minimizeWindow()`；恢复淡入同时覆盖 `Windowed`/`Maximized`/`FullScreen`；`ShellController` 的 native filter 拦截 `WM_SYSCOMMAND SC_MINIMIZE`（Win+Down / 任务栏点击 / shell 谓词）并转调 `minimizeWindow()`，所有入口统一 160ms 淡出后再 `showMinimized()` |
| 追加：标签加载动态图标 | ✅ | 加载中 favicon 位替换为旋转圆弧 Canvas（`RotationAnimator`，reduced motion 静态），底部进度条保留；`/slow` 实测 |
| 追加：链接拖到标签栏开新 tab | ✅ | 主窗注册 OLE `IDropTarget`（`LinkDropTarget`），解析 `UniformResourceLocatorW`/`CF_UNICODETEXT`/`text/uri-list`/`text/html` href；仅在标签条区域（顶部 40 逻辑 px，物理按 DPR 换算）接受，拖过时 QML 显示「松开以在新标签页打开链接」；实测从页面拖 Page Two Link 到标签栏 → session 出现第二个 tab |
| 追加：图片链接「另存到」 | ✅ | 右键「另存到…」→ Tender 风格选择器（文件名+后缀，保存目录/唯一化）→ `DownloadManager` 分段引擎下载（带 Cookie/Referer/UA/代理），即时写入下载列表与完成 Toast；实测保存 `saveout/pic.png` |
| 追加：Ctrl+=/- 缩放持久化 | ✅ | 根因：WebView2 导航时按自身 per-origin 地图重置 ZoomFactor，旧逻辑直接覆盖 tab.zoom 且 `applySavedZoom` 提前 return。修复：`m_zoomApplyInProgress` 守卫内部调用；engine `zoomChanged` 回退时若 store 有非 1.0 偏好则重新 `setZoom`；`NavigationCompleted` 再调 `applySavedZoom`；实测 Ctrl+= 写 zoom(1.1)，重启后 `devicePixelRatio 1.5→1.65 / innerWidth 1268→1153` |
| 追加：收藏夹弹层点击逐层 + 动效 | ✅ | 去掉 hover 自动展开（只点击展开一层，再次点击同层不重建）；弹窗整体 `PopFade` + 每列 150ms 淡入；实测宽度 420→816→1212 仅随点击变化，hover 不变；早帧（40ms）弹窗尚未显现证明动画生效 |
| 追加：全应用弹层动效 | ✅ | 新增 `qml/PopFade.qml`（fade+scale 0.94→1，160ms，OutCubic，reduced motion=1ms）；已接：omnibox 建议、主菜单、收藏夹菜单、右键菜单、书签/权限/外部协议/关闭确认对话框、保存/文件选择器、statusToast、下载 Toast、snap 预览、Settings 清数据/密码管理覆盖层、书签文件夹管理覆盖层、历史清空覆盖层、路由规则对话框；收藏夹栏/查找条改为进度动画 |
| 追加：清掉原生文件对话框 | ✅（临时方案，见 TODO） | `IFileOpenDialog`/`pickNativePath`/`pickNativeOpenFile` 全部删除；CSV/Cookie 导入、Ctrl+O、路由路径选择统一走 `openPicker` + `qml/SaveFileDialog.qml`（save/open/folder 三模式）；**用户已明确：不要再扩展 Breezer 自绘版本，用户将提供 Tender 选择器 API，届时替换**（见 §13.4 TODO） |
| 追加：Cookie 导入生效修复 | ✅ | 两处根因：① Netscape/未指定 SameSite 被设成 `NONE` 且非 Secure，Chromium 拒收 → 未指定默认 `Lax`，None 仅 Secure 时用；② `AddOrUpdateCookie` 异步，pending 场景在 controller ready 时先加 cookie 再 `GetCookies` 走一个轮询确认后才导航 pendingUrl；实测 `/echo` 收到 `cookie=m7c=val123` |

### 13.2 新增 / 改动文件

```
新增: qml/PopFade.qml                 弹层统一入场动画
新增: qml/SaveFileDialog.qml          仿 Tender FilePicker 的选择器（save/open/folder；**临时占位，待 Tender API 替换**）
新增: src/core/Crypto.{h,cpp}         DPAPI protect/unprotect、Chromium v10 AES-256-GCM (BCrypt)、generatePassword
新增: src/core/EdgeImport.{h,cpp}     Edge Login Data/Cookies 读取（v10 解密、v20 跳过计数）、Netscape cookies.txt、密码 CSV 解析
新增: assets/breezer.ico (重绘)       绿色树叶+微风 9 档 DIB+AND；docs/shots/m7-*.png 验证截图
改动: src/core/BrowserStore.{h,cpp}   folder parent_id 迁移 + 树操作（childFolders/rename/move/remove/folderPath/depth/folderInSubtree）；passwords 表与 CRUD
改动: src/core/Omnibox 不变            右键搜索复用 tb::searchUrl
改动: src/engine/BrowserEngine.h      addCookies() 虚接口
改动: src/engine/WebView2Engine.{h,cpp} addCookies(pendingCookies + SameSite 修复 + ready 时 cookie 轮询再导航)、fetchCookieHeader()、悬停/搜索/原生窗口侧不需要的接口未动
改动: src/shell/ShellController.{h,cpp} 文件夹嵌套/管理、密码管理/Edge 导入/CSV、Cookie 导入、另存到+DownloadManager、link drop OLE target、缩放持久化修复、自动填充、窗口淡入淡出 close 流程、openPicker 通用选择器(临时)、路由 pickPathAsync/pathPicked
改动: src/main.cpp 未改            CLI 不变
改动: qml/WindowShell.qml             开/关/最小化/恢复淡入淡出、半屏 snap 状态检测、snap 预览 PopFade
改动: qml/BrowserWindow.qml           压缩 chrome、书签栏 hover+动效、收藏夹多列点击树+动画、加载 spinner、所有弹窗 PopFade、另存到菜单、拖拽高亮、文件夹嵌套对话框、图片保存入口
改动: qml/NewTabPage.qml              常用站点悬停删除（事件隔离）、QuickChip 垂直居中
改动: qml/SettingsPage.qml            密码与 Cookie 区、密码管理覆盖层、清数据覆盖层动画
改动: qml/BookmarksPage.qml           文件夹管理覆盖层（新建/重命名/移动/删除）、全路径 chip、覆盖层动画
改动: qml/HistoryPage.qml             清空确认覆盖层动画
改动: qml/RoutingPage.qml             pickPathAsync + pathPicked 回填、规则对话框 PopFade
改动: qml/Expressive.qml / qml/DownloadsPage.qml / qml/InternalNav 等未动
改动: CMakeLists.txt                  新源文件、QML、bcrypt/crypt32
改动: tests/test_core.cpp             46 tests（+ nested folders/passwords/crypto/Edge CSV+Netcape 解析）
```

### 13.3 验证（2026-12-26，build/release 与 dist 同源）

- 构建：`cmake --build --preset windows-msvc-release --target Breezer BreezerTests --parallel 8` 通过；`BreezerTests.exe -platform offscreen` → **46 passed, 0 failed**（新增 `storesNestedFolders`、`storesPasswords`、`cryptoDpapiAndV10`、`edgeImportParsers`）。
- 真机（150% DPI，隔离 `--config-dir` + 本地 `serve.py`；脚本在 `C:/tmp/scratch/breezer-m7`，已清理）：
  - 压缩 chrome 截图（m7-newtab-topsites / 原 smoke）；查找条/书签栏出现均带动画（t43/t44）。
  - 书签栏 hover 弹出/收起（`t2-bar-revealed`、`t43/t44`）；嵌套 `学习→英语→听力→Echo Cookies` 点击逐层（窗口宽 420→816→1212，hover 不变，早帧不可见=动画）并点击书签导航成功（`M7 Echo — Breezer`）。
  - 密码自动填充：seed DPAPI 密码后 eval probe 读到 `u=alice, p=s3cretPass!`；`browser.db` Edge 导入 58 条 v10 → 去重落库 56 条；密码管理覆盖层列出并可用「生成密码」；设置页边固定显示已保存条数。
  - 缩放持久化：Ctrl+= → `zoom('127.0.0.1', 1.1)`；重启 eval `dpr=1.65, iw=1153`（基线 1.5 / 1268）。
  - 标签 spinner：`/slow` 加载中截到 tab 内旋转圆弧（`m7-tab-spinner.png`）。
  - Cookie：Netscape 文件经选择器导入（pick 后窗口关闭；同进程新标签打开 `/echo` → 服务端日志 `cookie=m7c=val123`）。
  - 另存到：右键图片链接 →「另存到…」→ 选择器（默认 `pic` / `png` / 上次保存目录）→ 确认 → `saveout/pic.png` 落地 + 下载 Toast。
  - Win+Left/Right/Down/Up 原生贴靠全部生效（rect `(0,0,1140,1328)` / `(1100,0,1140,1328)` / 最小化 / 还原）；主窗样式位 `THICKFRAME|MAXBOX|MINBOX|SYSMENU` 均为真；窗口最小化按钮淡出后 `IsIconic=true`，SW_RESTORE 恢复 1920×1230。
  - 链接拖到标签栏：从页面 Page Two Link 拖到标签条松开 → session.json tabs 增加 `M7 Page Two` 且激活，标题 `M7 Page Two — Breezer`。
  - 关闭/最小化动画：多次自动化 WM_CLOSE 正常退出（无卡死）；正常关闭后 session clean=true。
  - 全应用 QML 日志无 TypeError/ReferenceError。

### 13.4 已知限制 / TODO（接手先看）

- **Tender 选择器 API：已接入（2026-12-26）**。Tender 侧新增 `PickerIpcService`（`QLocalServer` 默认名 `Tender.Picker.v1`，JSON 行协议）并把 `FilePickerService` 泛化（自定义标题、调用方扩展名/默认扩展、`*.*` 全文件语义、`open/save/folder` 模式）；Breezer 侧新增 `TenderPickerClient`（`src/core/TenderPickerClient.{h,cpp}`，Qt 异步 `QLocalSocket`），`ShellController::openPicker` 优先走 Tender，Tender 不可用/超时/busy/locked/协议错误时回退到本地 `qml/SaveFileDialog.qml`（保留不扩展）。5 个调用点（图片另存到、导入密码 CSV、导入 Cookie 文件、Ctrl+O 打开本地文件、路由路径选择）无需改动上层 purpose 逻辑。测试用 `--tender-picker-ipc <name>`（Breezer）与 Tender `--allow-multiple --picker-ipc-name <name>` 对接 scratch 实例，避免碰真实实例。保存语义：Tender 只回路径，Breezer 的 `saveDialogConfirm` 继续做唯一化 `name (2).ext`。WebView2 网页 `<input type=file>` 仍不在范围内。
- TODO（用户新提，尚未实现，已评估可行）：下载队列参考 Tender 传输实现 → 优先级/pin/手动排序 + Tender 风格通知 + 任务栏/悬浮传输窗进度（`ITaskbarList3` 或移植 Tender 通知样式）+ 完成后自动撤销。
- TODO（仅方案，未实现）：omnibox 关键词推断搜索，建议本地规则 + 搜索引擎 suggest 接口混合。（2026-12-26 第二轮：L3 远程 suggest 已在本轮实现，详见 §14；L1 关键词规则/L2 搜索历史仍待做）
- **TODO（用户新提，尚未排查）**：exe 图标仍显示旧图标（`assets/breezer.ico` 绿色树叶版已重绘且 PE 资源 9 档 DIB 校验过，但用户看到 exe 图标未换）。待查：`tools/package.ps1` 是否把最新 RC/ICO 编进 dist、CMake RC 依赖是否触发重编、Windows Explorer 图标缓存（ie4uinit/重启资源管理器）、快捷方式缓存、是否被旧 `Breezer.exe` 拷贝覆盖、任务栏/窗口图标来源（`:/icons/breezer.ico`）是否同源。
- **TODO（用户新提，尚未排查/实现）**：B 站视频封面这类图片右键没有「图片另存为」。现状：`WebView2Engine` 从 `ContextMenuTarget::HasSourceUri/get_SourceUri` 取 `imageUri`，QML 仅在 `imageUri.length>0`（或链接 URL 后缀是图片的 `imageLinkCandidate`）时显示图片菜单；B 站封面可能是懒加载/CSS `background-image`/`<picture>`/`<canvas>` 或外层 `<a>` 包裹导致 target kind=Link/Page、`HasSourceUri=false`（待用 `--eval-file`/context probe 验证真实 DOM 与 target kind）。方向：右键时拿 `contextMenuInfo.x/y` 在页内用 `document.elementFromPoint(x,y)` 向上找 `img.currentSrc`/`<picture><source>`/`getComputedStyle(el).backgroundImage` 的 url 作为图片候选（异步补全后再弹菜单或直接提供给「另存到…」/「图片另存为…」；注意 CSS 背景/视频 poster/`<video>` 的 `poster` 也可作为候选）。
- **TODO（用户新提，尚未实现）**：收藏夹弹层里点击书签改为**新建标签页打开**，不覆盖当前标签页重定向。现 `folderMenu` 点击书签走 `browser.openSuggestion`/`openUrl` 覆盖当前标签；目标：`newTab(url)`（是否保留 Ctrl/中键/装饰键行为待定）；落点 `qml/BrowserWindow.qml` 的 `folderMenu` 书签点击回调（`openSuggestion` 或 `browser.newTab`），连带检查书签栏根书签点击与书签管理页点击是否同一口径。
- **TODO（用户新提，尚未实现）**：新标签页「常用站点」改**一行**且按**父站点**记录（用户举例：常看 B 站某个视频（他的例子「常看常乐」只是随手打的词，指“每次看都快乐”，不是站点名），存的应是 B 站而不是那个视频）。现状：`ShellController::topSites()` 只按 exact host 去重取最近 60 条历史前 6，标题用页面 title、URL 用具体页面（所以出现「困扰数学界多年的…」「DeepSeek - 探索…」这类视频/文章标题）；`qml/NewTabPage.qml` 用 `Grid { columns: Math.min(3, sites.length) }` 两行三列。目标：聚合到可注册域名/父站点（如 `bilibili.com`，子域名归并），标题/icon 用站点名（B 站、GitHub、知乎…，冷启动可用 host/favicon），点击进站点根或该站最常访问页待定，`removeTopSite` 按父站点清历史；布局改单行（超出可横向滚动或限制 5–6 个）。
- **TODO（用户新提，尚未实现）**：收藏夹横栏改为**浮层**，不占布局高度。现 `bookmarkBar` 出现时计入 `chromeHeight` 并把 WebView2 内容区推下去；目标：横栏覆盖在内容之上（QML 合成面在 WebView2 子 HWND 之上，可直接盖住或露出下方内容），`contentArea`/WebView2 bounds 不变，保留靠近弹出/移开收起与动画；相关 `qml/BrowserWindow.qml`（`chromeHeight`/`bookmarkBar`/`contentArea`）、`docs/UIUX.md` §4.4。
- 弹层动画目前为**入场**动画；关闭仍多为即时隐藏（Qt.Popup 点外自动隐藏 / 属性直接变 false），如需退场动效需另做延迟隐藏状态机。
- 密码管理器无"表单提交时抓取保存"提示；支持手动添加 / 密码生成 / DPAPI 加密存储 / 同源自动填充 / 右键填充；Edge 导入只解 v10（v20 App-Bound 跳过并计数，提示用 Edge 导出 CSV 再导入，CSV 导入已验证解析）。
- Edge Cookie 直接读取受 Edge 运行中锁定数据库影响：失败时给明确提示，改用 Netscape cookies.txt 文件导入（已验证生效）；v20 跳过。
- 原生 Snap Assist 候选列表仅依赖系统 snap 样式位（未逐项截图验证列表 UI）；Win+方向键与半屏状态已实测。
- 拖拽链接只接受 http/https 且只在标签条区域（顶部 40 逻辑 px）；不处理文件拖放。
- 书签文件夹管理覆盖层「移动」是按候选父目录轮换（防环/深度≤5 由 BrowserStore 校验），非拖放。
- 右键菜单：键盘 ↑↓/Enter/Esc + 边界 clamp + 滚动已实现；菜单项较多时用 Flickable。




---

## 14. 2026-12-26 第三轮：L3 远程搜索建议（omnibox suggest）

### 14.1 已实现

- **`src/core/SuggestProvider.{h,cpp}`**：
  - 纯函数：`suggestEndpointUrl(engine, query)`（bing/baidu/google/duckduckgo，query 百分号编码）、`suggestEndpointUrlWithBase`（测试/本地假服务器替换 scheme/host/port，保留 path+query）、`parseSuggestResponse`（按真实响应形状解析）、`suggestQueryForInput`（仅当输入经 `normalizeOmniboxInput` 判定为普通搜索时返回 true，`?词` 去 `?`；URL/本地文件/`breezer://`/空输入一律 false）、`suggestEngineLabel`。
  - 端点（2026-12-26 本机实测）：Bing `https://api.bing.com/qsonhs.aspx?type=cb&q=<q>&cb=` → `AS.Results[].Suggests[].Txt`（注意 `api.bing.com/osjson.aspx` 直连返回 204 空体，不能用）；百度 `https://www.baidu.com/sugrec?prod=pc&wd=<q>` → `g[].q`；Google `https://suggestqueries.google.com/complete/search?client=firefox&hl=zh-CN&q=<q>` → `[q,[...]]`；DuckDuckGo `https://duckduckgo.com/ac/?type=list&q=<q>` → `[].phrase`。本机直连：百度 200 ~0.3s、Bing 200、Google 需代理（7892 200 ~1s）、DuckDuckGo 超时。
  - `SuggestProvider`（QObject + QNetworkAccessManager）：每次请求先 `cancel()` 旧请求（abort + 断开回调 + seq 递增丢弃过期响应）；1.2s 超时 → `suggestionsFailed(engine,query,"timeout")`；HTTP 非 200 / 网络错误 → `suggestionsFailed`（UI 侧完全静默）；LRU 缓存 200 条 / 5 分钟（命中走 `QTimer::singleShot(0)` 异步发 ready 不重发请求）；最多 5 条；每请求 `m_nam->setProxy(ProxySettings::proxyForUrl(url))`（system/direct/custom 与下载引擎一致，custom 不可达不回落直连）；UA/Accept-Language 头。
- **`ShellController`**：`Q_PROPERTY(bool searchSuggestions)`、`Q_INVOKABLE setSearchSuggestions`、`Q_INVOKABLE requestOmniboxSuggestions(text)`、信号 `omniboxSuggestionsUpdated(query, rows)`；`start()` 创建 provider（代理取 `m_activeProxy`，`--suggest-base` 注覆盖）、连接 `suggestionsReady` 生成 `kind="suggest"` 行（`title=建议词`、`url=tb::searchUrl(term, engine)`、`subtitle="百度 建议"/"Bing 建议"`、`tabIndex=-1`）并发射；`loadSettings` 读 `browser.searchSuggestions`（默认 **true**）；`setSearchEngine` 切换时取消在途请求；`shutdown()` 取消。
- **`qml/BrowserWindow.qml`**：`omniboxPopup` 增加 `lastInput`/`lastQuery`；`refresh()` 记录并调用 `requestOmniboxSuggestions`；新增 `applyRemote(query, rows)`：query 必须等于 `lastQuery` 且当前输入框文本等于 `lastInput`（防抖期间旧响应丢弃），只保留本地行后把远程建议**追加在尾部**（按 URL 去重，总上限 11，保持 `selected` 不变）；`Connections` 接 `onOmniboxSuggestionsUpdated`；`kind==="suggest"` 用搜索图标；弹窗高度上限 360→420（ListView 同步）。
- **`qml/SettingsPage.qml`**：浏览器区新增「地址栏搜索建议」开关（说明输入内容会发给搜索引擎）。
- **`src/main.cpp`**：CLI 新增 `--suggest-base <url>`（GUI/探针测试用端点覆盖）、`--suggest-probe <text>`、`--suggest-probe-out <file>`、`--suggest-engine <name>`（无窗探针：打印/写入 JSON `{engine,query,endpoint,elapsedMs,ok,suggestions,error?}`，成功 exit 0、失败 exit 1）。
- **`LaunchOptions::suggestEndpointBase`** + `ShellController` 传给 provider。

### 14.2 新增 / 改动文件

```
新增: src/core/SuggestProvider.{h,cpp}
改动: src/shell/ShellController.{h,cpp}   provider 生命周期/信号/属性/设置/请求入口
改动: src/main.cpp                         --suggest-base / --suggest-probe / --suggest-probe-out / --suggest-engine + runSuggestProbe
改动: qml/BrowserWindow.qml                popup 异步合并/高度/图标/Connections
改动: qml/SettingsPage.qml                 「地址栏搜索建议」开关
改动: CMakeLists.txt / tests/test_core.cpp (+ suggestProviderParsesAndRequests，48 tests)
docs/shots: l3-suggest-on.png  l3-suggest-off.png  l3-suggest-probe-{baidu,bing,google,ddg-timeout}.json  l3-suggest-requests.jsonl
```

### 14.3 验证（2026-12-26，build/release 产物）

- 构建：`cmake --build --preset windows-msvc-release --target Breezer BreezerTests --parallel 8` 通过。
- 单测：`BreezerTests.exe -platform offscreen` → **48 passed, 0 failed**（新增 `suggestProviderParsesAndRequests`：4 引擎端点编码、真实响应形状解析、`suggestQueryForInput` 边界、本地假 HTTP 服务器下成功/上限 5/缓存不重发/在途取消丢弃过期响应/超时 failed/禁用不发请求）。
- `--suggest-probe`（`--config-dir` 隔离）：
  - 百度直连：`docs/shots/l3-suggest-probe-baidu.json` → ok=true，`["hello Kitty","hellotalk","hello树先生","hello是什么意思","hello语音"]`（321ms）。
  - Bing 直连：`l3-suggest-probe-bing.json` → ok=true（`hello windows`, `hello`, `hellotalk`, …，749ms）。
  - Google 走 `--proxy http://127.0.0.1:7892`：`l3-suggest-probe-google.json` → ok=true（487ms）。
  - DuckDuckGo 直连：`l3-suggest-probe-ddg-timeout.json` → ok=false `error=timeout`，1323ms，exit 1（静默降级，不影响本地候选）。
- 真机 GUI（150% DPI，build exe，隔离 `--config-dir`，`--suggest-base` 指向本地假 suggest 服务器，Ctrl+L 输入 ASCII）：
  - 开启（`browser.searchEngine=baidu`，默认 searchSuggestions=true）：输入 `hello` → 服务器收到 `GET /sugrec?...wd=hello` → 弹窗显示 `hello（搜索）` + `hello 建议一/二/三（百度 建议）`（`docs/shots/l3-suggest-on.png`），即远程建议追加在首行 action 之后。
  - 关闭（`browser.searchSuggestions=false`）：输入 `world` → 服务器零请求，弹窗只有 `world（搜索）` 首行、无远程行（`docs/shots/l3-suggest-off.png`）。
  - 请求日志：`docs/shots/l3-suggest-requests.jsonl`（on 仅一条 hello；off 零条）。
  - 本机 `dist/Breezer.exe` 当时有运行中的实例（未关闭用户实例），GUI 验证用 `build/release/Release/Breezer.exe` + Qt bin PATH。

### 14.4 本轮踩到的坑

1. **真机驱动时不要把主窗 Win32 `SetWindowPos(HWND_TOPMOST)`**：omnibox 弹窗是独立 `Qt.Tool | WindowStaysOnTopHint` 窗口；主窗被强置 TOPMOST 后弹窗落在主窗下面（EnumWindows 里主窗在弹窗之前），窗口截图/全屏截图都看不到弹窗（但窗口存在且尺寸正确）。正常前景激活（`SetWindowPos(hwnd, HWND_TOP)` + AttachThreadInput/SetForegroundWindow/SetActiveWindow/SwitchToThisWindow，不加 TOPMOST）即可看到弹窗浮在主窗上方。
2. `keybd_event` 的 Ctrl+L 在窗口未真正成为 foreground 时无效（`GetForegroundWindow()` 要校验）；文本用 `SendInput` `KEYEVENTF_UNICODE` 且每个事件间加 ~20-30ms 延迟才稳定；`SendInput` 返回值计数可自检（10 = 5 个字符 down+up）。
3. 内网假服务器测试时 `ProxySettings` 默认 system 模式但 `bypass` 含 `127.0.0.1`，QNAM 走直连；不影响 localhost 假服务器。
4. 百度响应 stdout 经 PowerShell 控制台显示会乱码（GBK 输出），但 `--suggest-probe-out` 写出的 JSON 文件本身是正确 UTF-8（用 Python `json.load(encoding='utf-8')` 核验）。
5. `QSettings` INI 里 `browser.searchEngine=baidu` / `browser.searchSuggestions=false` 位于 `[General]`，键名保留点号。

### 14.5 当前状态 / 待办

- L3 已完成并验证；L1（关键词→站点搜索）与 L2（搜索历史）未做。
- 工作区仍保留此前未提交的 **TenderPickerClient** 接入改动（`src/core/TenderPickerClient.{h,cpp}`、`main.cpp --tender-picker-ipc`、`ShellController` openPicker 优先走 Tender IPC、`tenderPickerClientProtocol` 测试）——用户要求「等 L3 做完一起理」。（2026-12-26 已提交：`6214968` + `57f5dbd`。）
- 其它新 TODO 见 §13.4（exe 图标未换、收藏夹弹层打开改为新标签页、常用站点改一行+父站点、书签栏浮层不占高度）。

---

## 15. 2026-12-26 第四轮：§13.4/§14.5 待办 + 用户遗留问题（已实现并验证）

### 15.1 范围与结论

| 项 | 状态 | 说明 |
|---|---|---|
| exe 图标未换排查 | ✅ 无需改代码 | `assets/breezer.ico` 绿色树叶版已是 PE 资源（9 档 DIB）与 `:/icons/breezer.ico` 同源；`build`/`dist`/`Win32 Shell` 取到的 32px 图标中心色 `(213,230,217)`（新）而非旧蓝色；仅 `build/release/Release/TenderBrowser.exe`（改名残留）是旧蓝图标。若用户仍见旧图标，是旧 TenderBrowser.exe 快捷方式或 Explorer 图标缓存。 |
| 收藏夹点书签新标签页打开 | ✅ | `folderMenu.activateItem`、书签栏根书签、`BookmarksPage` 行点击统一 `browser.newTab(url)`，不覆盖当前页。 |
| 常用站点一行 + 父站点聚合 | ✅ | `Omnibox.cpp` 新增 `parentSiteDomain` / `siteDisplayName`；`ShellController::topSites` 按父站点分组（`space/www.bilibili.com`→B站、`news.sina.com.cn`→新浪、IP/localhost 保留、非默认端口标题带 `:port`），最多 6 个；`removeTopSite` 按父站点清历史；`NewTabPage` 改单行横向 Flickable（tile 104×84）。 |
| 书签栏改浮层不占布局 | ✅ | **关键坑：主窗内 QML overlay 会被 WebView2 子 HWND 盖住**（只有内容区外 9px 边缘可见）。改为独立 `Qt.Tool` 窗口 `bookmarkBarWindow`（`objectName: bookmarkBar`），贴主窗 content 顶部，无边框/不抢焦点、随主窗 x/y/width 绑定；`chromeHeight` 不再含书签栏高度，`contentArea`/WebView2 bounds 不随展开变化。悬停 chrome 底部 14px 热区触发、移开 380ms 淡出；`win.active` 变化时收起。实测内容区像素位置不变、展开/收起 diff 验证通过。 |
| B 站封面图右键「图片另存为」 | ✅ | `WebView2Engine` 在文档创建时注入 DOM 探针（记录右键/指针位置、`elementFromPoint` 向上找 `img.currentSrc`、`<picture>`、`<video poster>`、CSS `background-image`，绝对化 URL）；`ContextMenuRequested` 无 `imageUri` 时异步 ExecuteScript 补候选。**坑：`decodeExecuteScriptResult` 会把 `JSON.stringify(obj)` 直接解成 object，不能只按 string 处理**。实测 CSS 背景封面（包在 `<a>` 内）右键出现「在新标签页中打开图片 / 图片另存为… / 复制图片地址 / 另存到…」。 |
| omnibox L1 关键词搜索 | ✅ | `Omnibox::keywordSearchUrl`：`<keyword> <query>` → 站点搜索（bili/bz、gh、zh、bd、bing、g、yt、tb、jd、w、mdn、npm、ddg）；首行建议副标题「在 X 搜索」。无 query 或首 token 像 URL 时仍按原规则。 |
| omnibox L2 搜索历史 | ✅ | `BrowserStore` 新增 `search_history(term,last_used,use_count)`（大小写不敏感去重、计数递增、300 条上限）；`navigateRequested`/`openSuggestion` 记录搜索词；建议列表加入 `kind=searchhistory` 行（输入匹配含子串、空输入显示最近 3 条「最近搜索」）；清历史/清浏览数据一并清。 |
| 下载队列 Tender 风格 | ✅ | `DownloadManager` 新增 `moveQueued(key,±1)` / `pinQueued(key)` / `queuedKeys()`；`ShellController` 暴露 `moveDownload`/`pinDownload`、`downloads()` 补 `canMoveUp/canMoveDown/canPin/queueIndex`；工具栏下载按钮改开浮层传输面板并显示进行中 badge；新增独立 `transferPanel` Tool 窗（底部右侧、不抢焦点）列出进行中/排队/暂停/完成行，排队行可上移/下移/置顶，支持暂停/继续/取消/重试/打开文件夹/移除记录；`ITaskbarList3` 任务栏进度（活动 NORMAL / 仅暂停 PAUSED / 全结束 NOPROGRESS，无总长 INDETERMINATE）；下载开始自动弹出、全部完成后 3.5s 自动隐藏。**用户裁决：通知就用 Breezer 自己的，不接 Tender 通知接口。** |
| Tender Picker API 查缺补漏 | ✅ | 对照 `Tender/docs/PICKER-API.md`：请求字段限长（title 200/filter 500/startDir 1024/suggestedName 260/defaultExt 32/requester 128/id 128）避免服务端直接 error；`folder` 返回目录校验存在性后再交付；补测试 cancelled 不回退、busy、响应 id mismatch、超长截断；5 个调用点与回退策略已符合文档。 |
| 历史/书签/下载页居中 | ✅ | 三个页面统一 880px 居中列：header、InternalNav、searchBox/ListView 都用 `contentX/contentW`；Downloads 新增同款属性。用户截图指出的 header 贴左已修复。 |

### 15.2 新增/改动文件

```
改动: src/core/Omnibox.{h,cpp}          keywordSearchUrl、searchQueryForInput、parentSiteDomain、siteDisplayName
改动: src/core/BrowserStore.{h,cpp}     search_history 表 + SearchTerm/searchHistory/addSearchTerm/clearSearchHistory
改动: src/shell/ShellController.{h,cpp} topSites 父站点聚合、removeTopSite、搜索历史记录/建议、队列排序/pin、传输面板状态、任务栏进度、openSuggestion 记搜索历史、folder 校验
改动: src/core/TenderPickerClient.cpp   请求字段限长
改动: src/core/download/DownloadManager.{h,cpp}  moveQueued/pinQueued/queuedKeys
改动: src/engine/WebView2Engine.cpp     右键 DOM 图片探针（注入 + 异步补 imageUri）
改动: qml/BrowserWindow.qml             chrome 高度不含书签栏、浮层书签栏独立 Window、书签新标签页、传输面板+badge、搜索历史图标、active 失焦收起
改动: qml/NewTabPage.qml                常用站点单行 Flickable
改动: qml/BookmarksPage.qml             行点击新标签页
改动: qml/HistoryPage.qml / BookmarksPage.qml / DownloadsPage.qml  880px 居中列
改动: tests/test_core.cpp               +关键词/父站点/搜索历史/队列 pin/排序/picker cancelled/busy/id/截断断言
docs/shots: m8-topsites-single-row.png m8-bookmark-bar-overlay.png m8-context-image-actions.png
            m8-transfer-panel-{active,done,autohidden}.png m8-{history,bookmarks,downloads}-centered.png
```

### 15.3 验证

- 构建：`cmake --build --preset windows-msvc-release --target Breezer BreezerTests`；`tools/package.ps1` 更新 `dist/Breezer.exe`（与 build 同 SHA 大小）。
- 单测：`BreezerTests.exe -platform offscreen` → **48 passed, 0 failed**（新增 L1/L2/父站点/store 搜索历史/队列 pin 与顺序/picker busy-cancel-mismatch/字段截断断言）。
- 真机（150% DPI，隔离 `--config-dir`，本地快/慢 HTTP 测试站）：
  - 新标签页：单行 5 个站点（B站/GitHub/新浪/127.0.0.1:端口 区分），hover 删除按钮保留（`m8-topsites-single-row.png`）。
  - 书签栏：悬停 chrome 底部 → 独立浮层窗口出现在内容顶部（`m8-bookmark-bar-overlay.png`）；页面内容位置不变（对比 baseline 仅书签栏区域像素变化）；移开 800ms 后与 baseline 完全一致（0 像素差）。
  - 右键 CSS background-image 封面（`<a>` 包裹）→ 菜单含图片 4 项（`m8-context-image-actions.png`）。
  - 下载：点击慢速 32MB 链接 → 传输浮层自动出现（`下载中 · 4.06 MB / 32.0 MB · 2 流`、暂停/取消；工具栏 badge `1`；任务栏按钮进度条）；完成后行变「已完成 · 32.0 MB」+ 完成 Toast；约 15s 后面板与 Toast 自动消失（`m8-transfer-panel-*.png`、裁剪像素比对）。
  - 历史/书签/下载页居中列截图（`m8-*-centered.png`）。
  - 多轮启动/退出无 QML TypeError/ReferenceError。

### 15.4 已知限制 / 注意

- 书签栏浮层是独立 Tool 窗口：主窗失焦时自动收起（hover 触发依赖主窗活动）；不是 Qt.Popup，不抢占页面点击。
- 右键图片探针只在主文档 world 注入；跨域 iframe 内的背景图可能拿不到候选（原生 `HasSourceUri` 图片仍正常）。
- 下载队列排序/置顶仅作用于 `queued` 任务；对象为 `m_queue` 顺序（内存态，不持久化）；进行中任务不参与排序。
- 导出/下载完成为止的 toast 仍是单条队列（原有行为）。
- 搜索历史最多 300 条，只在输入法/键盘或点击建议时记录；从书签/历史直接导航不记搜索词。
- 任务栏进度在多窗口时每个窗口按自己的 `m_downloads` 反映；主窗口关闭后由其他窗口接管。
- L1 关键词表为内置常量（见 `Omnibox.cpp` keywordTable），暂不支持用户自定义关键词。

---

## 16. 下一轮需求（2026-12-26 用户提出，暂未实现）

> 用户要求先记入 handoff，本轮不实现。

### 16.1 omnibox 范围澄清 + 首页搜索也要 L3

- 用户原话：**"omnibox 我让你做的是 L3，你实现 L1 L2 干啥呢？现在也不必 revert，做 L3 就是了"**、**"首页的搜索也得 L3，你现在只做了导航栏那块"**。
- 现状：工具栏 omnibox 的 L3 远程 suggest 在 §14 已接入（`SuggestProvider` + `requestOmniboxSuggestions` + `omniboxPopup.applyRemote`），本轮又额外做了 L1 关键词搜索与 L2 搜索历史（用户未要求，但明确不 revert，**保留**）。
- 缺口：**新标签页（`qml/NewTabPage.qml` 的 `newTabInput`）没有远程搜索建议**，只有回车 `browser.navigateRequested(t)` 直接跳转。需让新标签页搜索框也走 L3：复用 `SuggestProvider`（设置开关 `browser.searchSuggestions`、搜索引擎 `browser.searchEngine`、`--suggest-base` 探针 override），输入防抖后显示远程建议列表（含 `?` 前缀/中文/空格查询），支持 ↑↓/Enter/Esc 或点击，建议选择记录沿用 L3 路径。
- 落点：`qml/NewTabPage.qml`、`src/shell/ShellController.{h,cpp}`（复用/扩展 `requestOmniboxSuggestions`/`omniboxSuggestionsUpdated` 或新增通用 suggest 通道）、必要时 `SuggestProvider.*`；验收：新标签页输入触发 suggest 端点请求并展示建议，开关关闭时零请求。

### 16.2 omnibox 建议弹窗左上/右上角漏方角（截图 `$$IMG12$$`）

- 现象：建议弹窗（`omniboxPopup` / `omniCard`）顶部两角可见方角漏出（窗口矩形底色/阴影/圆角裁切不干净）。
- 现状：`qml/BrowserWindow.qml` 的 `omniboxPopup` 是 `Window { color: "transparent"; flags: Qt.Tool | Qt.FramelessWindowHint | ... }`，`omniCard` 有 `radius: Expressive.shapeLg` + `clip: true`，外层窗口透明；但截图显示顶部左右仍露出方角（疑似 Windows 无边框透明窗口/分层窗口未做圆角区域裁切，或 `PopFade` scale 缩放时/窗口背景残余；参考主窗用 `SetWindowRgn(CreateRoundRectRgn)` 裁圆角，或检查 `Qt.NoDropShadowWindowHint`、`color: "transparent"`、窗口层 shader/alpha）。需对所有独立弹层 Window（omniboxPopup/菜单/右键/传输面板/toast/书签栏）统一核查方角。
- 落点：`qml/BrowserWindow.qml`（`omniboxPopup`/`omniCard` 及同类 window）、`src/shell/ShellController.cpp`（若需对 tool 窗应用 `SetWindowRgn` 圆角或 WM_NCCALCSIZE/透明修复）。

### 16.3 常用站点排除默认搜索引擎

- 现象：新标签页「常用站点」把 `bing.com`、`duckduckgo.com`（以及默认搜索引擎条目）纳入了 top sites，用户认为不对。
- 现状：`ShellController::topSites()` 直接按历史聚合父站点，未排除搜索引擎域名；`Omnibox.searchUrl` 支持 bing/baidu/google/duckduckgo。搜索历史（L2）新建的记录也把搜索词转成搜索 URL 但未写入 history 表；topSites 的来源仍是 `history` 表（用户访问过的搜索页会进来）。
- 目标：topSites 排除默认搜索引擎相关域名（bing.com、baidu.com、google.com、duckduckgo.com 及其常见子域；可按当前 `browser.searchEngine` 与内置搜索域集合过滤，同时考虑 `google.com.hk` 等）；只影响常用站点聚合，不删历史记录；如用户仍手动访问搜索站要保留？需按用户口径只排除默认搜索引擎。
- 落点：`src/shell/ShellController.cpp::topSites()`（可在 `Omnibox` 提供 `isSearchEngineDomain(host)` 纯函数以便单测）、`tests/test_core.cpp`。

### 16.4 收藏夹栏改到左侧 + 靠近 hover 弹出

- 用户原话：**"我想把收藏夹栏改作靠左，同时是接近就会弹hover，现在是靠上，而且只有接触到顶栏才会"**。
- 现状：本轮 §15 已把书签栏改成独立的顶部浮层 `Qt.Tool` 窗口（`bookmarkBarWindow`，贴 content 顶部 y = `chromeHeight`，靠悬停 chrome 底部 14px 触发）；用户要的是**靠左竖排浮层**（类似 Tender 左侧抽屉/侧栏），鼠标靠近窗口左边缘（或左侧热区）即自动弹出，移开延迟收起，不占布局宽度/高度，覆盖在 WebView2 内容上。
- 需重做：`qml/BrowserWindow.qml` 的 `bookmarkBarWindow` 改为左侧竖向窗口（x = win.x + frameInset，y = chrome 底/content top，width≈200-240、height 随条目数/固定上限滚动），触发区从 chrome 底部改为窗口左侧热区（注意不抢左边 6px resize grip，可放在 `frameInset` 内侧左右？与 `WindowShell` resize grips z/宽度协调）；书签项/文件夹弹层弹出位置改为贴左侧项右侧；保留设置开关/空书签隐藏/失焦收起；与 `docs/UIUX.md §4.4` 同步。

### 16.5 B 站「稍后再看」点击跳转空链接（截图 `$$IMG13$$`）

- 现象：B 站视频卡片右上角/播放器场景的「添加至稍后再看」按钮，点击后本应只执行“加入稍后再看”不导航，但 Breezer 里点击跳转到了一个空链接/空白页（原视频不跳转）。
- 现状：`WebView2Engine` 拦截 `newWindowRequested` 仅处理 `userInitiated` 弹窗；`NavigationStarting` 目前只拦内部 scheme/外部协议/路由 Redirect；对空 `href`、`javascript:` 链接或 B 站"稍后再看"的异步 JS/空窗口行为没有专门处理。截图显示按钮上有「添加至稍后再看」浮层，说明站点 DOM 正常渲染。
- 需排查：用 `--eval-file`/CDP 检查 B 站该按钮的 DOM（`<a href="">`/`javascript:;`/`<button>` + click handler）、点击时触发的导航 URL / `window.open` / `NavigationStarting` 日志（是否 `breezer://` / `about:blank` / 空 URI 被当成导航）；若站点用 `href="#"` 或空字符串触发默认导航，不应在 Breezer 里把空 URL 导航成空白页（可拦截空/相同页导航或交给站点 preventDefault；参考浏览器对 `javascript:`/空 href 的处理）。同时检查 B 站 `稍后再看` 是否走 `webview->open`/`window.open` 弹窗导致 `newWindowRequested` 处理异常。
- 落点：`src/engine/WebView2Engine.cpp`（`NavigationStarting`/`newWindowRequested`/CDP evaluate）、`src/shell/ShellController.cpp`（空 URL 导航/弹窗策略）、必要时 `NavigationRules`；验收：加载 B 站视频页，点击「稍后再看」不产生空页导航、URL 不变、按钮状态/提示正常。

### 16.6 本轮之外注意

- 用户对本轮 L1/L2：不 revert，保留现状；后续需求优先级以 §16.1（新标签页 L3）、§16.2（弹窗方角）、§16.3（排除搜索引擎）、§16.4（左侧收藏夹栏）、§16.5（B 站稍后再看）为准。

---

## 17. 2026-12-26 第五轮：§16 全部完成并验证

### 17.1 范围与结论

| 项 | 状态 | 说明 |
|---|---|---|
| §16.1 新标签页 L3 搜索建议 | ✅ | `qml/NewTabPage.qml` 搜索框接入同一 `SuggestProvider` 通道：输入 150ms 防抖 → `browser.omniboxSuggestions(text)` 本地行 + `requestOmniboxSuggestions(text)` 远程行（`omniboxSuggestionsUpdated` 按 query+输入文本校验后追加，上限 11）；建议面板独立浮层（圆角 `shapeLg`、PopFade、行 `shapeMd`）；↑↓/Enter/Tab/Esc/点击，选择走 `browser.openSuggestion`（记录搜索历史）。开关关闭时零请求。 |
| §16.2 弹窗方角 | ✅ | 根因：`omniCard` 圆角 16 无圆角裁剪，满宽 ListView 首行选中底色与底部 footer 矩形以方角盖住卡片圆角弧线。修法：ListView 左右/上 margin 6 + 行 `radius: shapeMd`；footer 内缩 1px、高 33、`radius: shapeLg - 1`。像素级验证：弹窗四角对角线前 7px 均为页面背景，第 7-9px 依次是边框/卡片色（与圆角一致），无方角漏出。 |
| §16.3 常用站点排除搜索引擎 | ✅ | `Omnibox::isSearchEngineDomain(host)`（bing.com/baidu.com/duckduckgo.com 及其子域；`google.*` 仅 `google.com.<cc>` / `google.co.<cc>` / `google.<tld>`，拒绝 `google.evil.com`/`mybing.com`）；`ShellController::topSites()` 跳过这些 host，不删历史。 |
| §16.4 左侧收藏夹栏 | ✅ | `bookmarkBarWindow` 改为左侧独立浮层 Tool 窗（宽 220、左缘 `frameInset`、顶部 `chromeHeight + 6`、竖向 Flickable 列表）；左缘热区 `barRevealTrigger` 放 z 900（高于 WindowShell resize grip 850，HoverHandler 被动不抢拖动）；WebView2 覆盖内容区时由注入 DOM 探针 `mousemove clientX<=10` → `window.chrome.webview.postMessage({type:'edgeHover',near})` → `WebMessageReceived` → `contentLeftEdgeHoverChanged` → `ShellController::contentEdgeHover`（新 Q_PROPERTY）触发（最大化 frameInset=0 时依然可触发）；移开 380ms 收起，folderMenu 关闭时若指针不在栏上重新起计时；点击页面/工具栏（`blurChromeInputs`）或从文件夹菜单打开书签时自动收起（解决 popup 抓鼠标导致 `barHover` 停留旧的 true）；文件夹弹层改为在条目右侧打开；设置页文案改为「显示收藏夹栏」。 |
| §16.5 B 站稍后再看空跳转 | ✅ | 根因（借用用户登录态 + 复制 `%APPDATA%\Breezer\WebView2` 到 scratch 复现）：B 站首页卡片「添加至稍后再看」成功（API code=0）后触发 `WatchlaterPip`（`!HAVE_USED_WL_PIP` 时调用 `d.open()`）→ `documentPictureInPicture.requestWindow()`；WebView2 把 Document PiP 请求报成 `NewWindowRequested(uri="about:blank", userInitiated=1)` → Breezer 开了空白新标签。修法：`WebView2Engine` 的 `NewWindowRequested` 对 `tb::isIgnorablePopupUrl(url)`（空/`about:blank`/`javascript:`）直接 `put_Handled(TRUE)` 且不发 `newWindowRequested`。实测：点击后 URL 仍在哔哩哔哩首页、toview/add code=0，不再出现空白标签。 |

### 17.2 新增 / 改动文件

```
改动: src/core/Omnibox.{h,cpp}            isSearchEngineDomain
改动: src/core/NavigationRules.{h,cpp}    isIgnorablePopupUrl
改动: src/engine/BrowserEngine.h          contentLeftEdgeHoverChanged 信号
改动: src/engine/WebView2Engine.cpp       空白 popup 忽略；DOM 探针 postMessage 左缘 hover；WebMessageReceived 解析
改动: src/shell/ShellController.{h,cpp}   contentEdgeHover 属性/更新、topSites 排除搜索域、标签切换/导航时复位
改动: qml/BrowserWindow.qml               omnibox 弹窗圆角修复；左侧收藏夹栏 + 热区 + 悬停收起；folderMenu 关闭重起计时
改动: qml/NewTabPage.qml                  新标签页搜索 L3 建议（本地+远程、键盘/点击）
改动: qml/SettingsPage.qml                「显示收藏夹栏」文案
改动: docs/UIUX.md §4.4                   更新为左侧收藏夹栏
改动: tests/test_core.cpp                 +filtersSearchEngineDomains、ignoresBlankPopupUrls（50 tests）
docs/shots: m9-newtab-suggest.png m9-omnibox-popup.png m9-bookmark-rail.png m9-bookmark-rail-folder.png m9-maximized-rail.png
```

### 17.3 验证（2026-12-26）

- 构建：`cmake --build --preset windows-msvc-release --target Breezer BreezerTests --parallel 8` 通过。
- 单测：`BreezerTests.exe -platform offscreen` → **50 passed, 0 failed**（+2）。
- §16.1 真机（隔离配置 + 复制用户 WebView2 配置 + 本地假 suggest 服务器 `--suggest-base`，150% DPI）：点击新标签搜索框输入 `hello` → 本地 `hello 搜索` 行 + 3 条「百度 建议」远程行；`↓` 选中「hello 建议一」，Enter → 导航到 `www.baidu.com/s?wd=hello%20建议一`；服务器日志记录 `/sugrec?prod=pc&wd=hello`。
- §16.2 像素核验：`B-omnibox.png` 弹窗（640×200 逻辑）四角对角线均为「背景 7px → 边框 → 卡片色」，首行选中态圆角内缩不再盖角。
- §16.4 真机：非最大化悬停窗口左缘 → 左侧浮层（娱乐/学习/平时）出现、移入保持、点文件夹右侧弹出三书签列、移开后收起；最大化 B 站页面（frameInset=0）悬停屏幕左缘 → JS 探针桥接触发左侧浮层出现、移开后消失。`qml-*.err` 无 QML 报错。
- §16.5 真机（复制用户登录态）：首页 watch-later 点击前后 top URL 保持 `https://www.bilibili.com/`，API `toview/add` code=0；测试中添加的 2 条视频已通过 `toview/del` 从用户稍后再看移除（复检列表已不在）。
- §16.3 真机：新标签页常用站点显示 B站/知乎/Gitee/GitHub/DeepSeek，搜索引擎域名不再出现（复制的真实历史里含 baidu/bing）。

### 17.4 注意 / 遗留

- 新标签页 L3 的本地行复用 `omniboxSuggestions`（含搜索/关键词/标签/书签/历史/搜索历史），远程行追加在尾部；空输入不弹面板。
- 左缘 hover 桥只上报 `clientX <= 10` CSS px；若页面缩放到 >100% 触发带略变窄（逻辑像素统一），可接受。
- `bookmarksBar()` 仍只返回根文件夹 + `folder_id=0` 书签；左侧栏点击文件夹走既有 `folderMenu`（多列树），位置在条目右侧。
- 验证用复制的 WebView2 配置目录位于 `C:/tmp/scratch/breezer-m9/wv-user`（收尾已清理）；用户真实配置未改。

### 17.5 追加（2026-12-26）：常用站点一行 7 个

- `ShellController::topSites()` 上限 6 → **7**；`qml/NewTabPage.qml` tile 尺寸 104×84 → **88×76**（圆角 `shapeLg`、favicon 28、文字 11px、删除按钮 18×18），间距仍 8 → 7×88+6×8=664 ≤ 680（列宽），一行可完整显示 7 个（窄窗口仍横向滚动）。
- 真机截图（7 个站点：DeepSeek/知乎/B站/Gitee/GitHub/微博/淘宝）：`docs/shots/m9-newtab-7sites.png`。

---

## 18. 下一轮需求 / 方案（2026-12-26 用户提出，尚未实现）：网页 `input[type=file]` 接入 Tender Picker（含多文件修改建议）

> 需求：网站请求打开本地文件（`<input type=file>` 弹出的选择器）改走 Tender 的 Picker API（`Tender.Picker.v1`，即 Breezer 现有的 `TenderPickerClient` + `openPicker()` 通道），而不是 WebView2 原生对话框。用户已确认要写进 handoff，**本轮不实现**。

### 18.1 结论

- **可行，但不能在 WebView2 引擎层接管**：WebView2 SDK `1.0.3719.77` 的 `WebView2.h` 没有任何文件选择器钩子（无 picker / FileDialog / ShowOpenFile / FileSystemAccess，下载相关的只有 `add_SaveFileSecurityCheckStarting`）。原生 `<input type=file>` 对话框无法像 `DownloadStarting` / `NewWindowRequested` 那样被引擎事件拦截。
- 可行路线是 **DOM 拦截 → 宿主弹 Tender Picker → 回填 `File` 到 input**：
  - 注入脚本 capture 阶段 `click` 拦截 `input[type=file]`（含 `<label for>` 与 `input.click()`），`preventDefault` + `stopImmediatePropagation`，读 `multiple`/`accept`，`chrome.webview.postMessage({type:'filePickerRequest', ...})`；
  - 宿主复用 `ShellController::openPicker`（Tender 优先、`busy/locked/unavailable/error` 回退本地 `SaveFileDialog`）；
  - 选中后宿主读文件 → 页面构造 `File` → `DataTransfer` → `input.files=dt.files` → 派发 `input`/`change`。
- **单文件上传**已可完整实现；**多文件上传**需要先给 Tender Picker API 加 `multi` 支持（v1 目前 `multi:true` 直接报错），或在 Breezer 侧连续弹多次单选（体验差，不推荐）。

### 18.2 已证事实（2026-12-26，本机）

| 项 | 事实 | 证据 |
|---|---|---|
| WebView2 文件选择器 | SDK 无任何文件选择器/对话框 API | `~/.nuget/packages/microsoft.web.webview2/1.0.3719.77/build/native/include/WebView2.h` 全文件搜 picker/FileDialog/ShowOpenFile 零命中；只有 `SaveFileSecurityCheckStarting` |
| Tender Picker v1 多选 | `multi` 必须是 `false`；`true` → `error: multi-select is not supported`；响应 `paths` 是数组（为未来多选留形状），v1 恒 1 个 | `Tender/docs/PICKER-API.md` §2/§3/§7；`Tender/src/core/PickerIpcService.cpp:210-211`（拒 `multi`）、`:261`（写死 `req.multi=false`）；`Tender/src/core/FilePickerService.cpp:1283-1286`（`selectAll()` 空实现，注释 "Picker selection is single-item; no multi-select."） |
| Tender 选择模型 | `FileListModel` 已具备多选原语：`selectOnly(row)` / `selectRange(from,to,add)` / `selectPaths(names)` / `selectAll()` / `selectedPaths()` / `selectedCount()`；QML 网格点击已把 `ctrl/shift` 传给 `Picker.selectRow(index, ctrl, shift)`，但 `FilePickerService::selectRow` 用 `Q_UNUSED(ctrl); Q_UNUSED(shift)` 并固定 `selectOnly(row)` | `Tender/src/core/FileListModel.h:77-87`；`FilePickerService.cpp:1243-1258`；`qml/FilePickerWindow.qml:834-838` |
| Tender IPC 响应 | `PickerIpcService::makeResponse(id,result,paths,error)` 已接收 `QStringList` 并序列化为 `paths` 数组（转 Windows 反斜杠）；`finish()` 也是 `QStringList` | `Tender/src/core/PickerIpcService.cpp:181-188, 269-282` |
| Tender Shell 结果回传 | `handlePickerIpcRequest` 只把 `mode` 映射成 `openFile/pickFolder/saveFile` 调 `openPickerInternal`（不传 multi）；`handlePickerResult(accepted, path)` 单路径，API requester 时 `finish("ok", {path}, "")` | `Tender/src/shell/ShellController.cpp:2202-2264`；`openPickerInternal` 声明 `ShellController.h:696` |
| Breezer 侧现状 | `TenderPickerClient::Request` 已有 `multi` 字段且 `buildRequestJson` 已写 `multi`；`parseResponse` 已解析完整 `paths` 数组；但 `pick()` 的完成回调只取 `paths.first()`，`finished(result, path, error)` 只传单路径。`openPicker()` 目前不设 `multi`，且新请求会取消上一个 pending picker（`m_pickerPending`） | `TenderBrowser/src/core/TenderPickerClient.h` / `.cpp:53,69-88,150,186`；`ShellController.cpp:2900-2970, 3043-3055` |
| Breezer 注入/消息通道 | `kContextMenuDomProbe` 在每个文档创建时注入（已有 `mousemove`/`contextmenu` 监听），`WebMessageReceived` 目前只识别 `{type:'edgeHover'}` | `src/engine/WebView2Engine.cpp:66`（脚本）、`:718-736`（WebMessageReceived） |
| Breezer 本地回退 | `SaveFileDialog.qml` 的 open 模式也是单选；`LocalStaticServer` 已有 127.0.0.1 + 32hex token + Range，可作大文件 fetch 源（注意站点 CSP `connect-src`） | `qml/SaveFileDialog.qml`；`src/core/route/LocalStaticServer.h` |

### 18.3 Breezer 侧实现设计（单文件 + 多文件）

**A. 注入脚本（`WebView2Engine.cpp` 的 `kContextMenuDomProbe` 同一 IIFE 内追加）**

1. `window.__breezerFileInputs = {}`（id → input 元素映射，便于回填）。
2. `click` capture 监听（`addEventListener('click', handler, true)`）：
   - 命中判定：`e.target` 是 `input[type=file]`，或 `e.target.closest('label[for]')` 对应的 `document.getElementById(label.htmlFor)` 是 `input[type=file]`；
   - 用户手势门槛：`navigator.userActivation && navigator.userActivation.isActive` 为 false 时**不拦截**（防恶意站点循环弹选择器；注意 `input.click()` 由用户点击 handler 触发时 `isActive` 仍为 true）；
   - `e.preventDefault(); e.stopImmediatePropagation();`（必须在火狐/站点监听前；确保不会触发站点自己的点击逻辑或原生对话框）；
   - 生成 id（如 `Date.now().toString(36) + random`），`window.__breezerFileInputs[id] = input`；
   - `read multiple = !!input.multiple`，`accept = input.getAttribute('accept') || ''`，`webkitdirectory = input.hasAttribute('webkitdirectory')`（为 true 时直接放行原生：`webkitRelativePath` 无法伪造）；
   - `window.chrome.webview.postMessage(JSON.stringify({type:'filePickerRequest', id, multiple, accept}))`。
3. 回填 API：`window.__breezerDeliverFiles = function(id, files)`，`files` 为 `[{name, mime, b64}]`：
   - 每个 b64 → `atob` → `Uint8Array` → `new File([bytes], name, {type: mime || ''})`；
   - `var dt = new DataTransfer(); files.forEach(f => dt.items.add(f));` → `input.files = dt.files`；
   - 依次派发 `new Event('input',{bubbles:true})`、`new Event('change',{bubbles:true})`；
   - 清理 `__breezerFileInputs[id]`，返回 `'ok'`（或错误字符串）。
   - 另提供 `window.__breezerCancelFileInput(id)` 只清理映射（用户取消选择时调用）。
4. 大文件不走 base64 的备选：宿主把选中文件临时注册到 `LocalStaticServer`（新 `urlForTempFile(path)` 或复用 `urlForLocalPath` 的 root 注册 + 一次性 token），页面 `fetch(url) → blob() → File`；风险是站点 CSP `connect-src` 可能禁止 localhost。建议**先做 base64 方案并设阈值**（如单文件/总大小 ≤ 32 MiB；`ExecuteScript` 字符串总大小上限需实测，分块可写到 `window.__breezerFileChunks[id]` 再组装）。

**B. 引擎层（`BrowserEngine.h` / `WebView2Engine.cpp`）**

- `WebMessageReceived` 解析 `{type:'filePickerRequest', id, multiple, accept}` → 发新信号
  `void fileInputRequested(const QString &id, bool multiple, const QString &accept)`（加到 `BrowserEngine.h` 信号表）。
- `WebView2Engine` 需暴露两个方法给 Shell：`deliverFiles(const QString &inputId, const QList<QFileEntry>&)`（内部生成 `__breezerDeliverFiles` 脚本并 `ExecuteScript`）、`cancelFileInput(const QString &inputId)`。
- 多标签注意：信号连接时带 `tabId`（如 `contentLeftEdgeHoverChanged` 的写法，`ShellController.cpp:1514`），只处理 activeTab 或按 tabId 记录归属引擎。

**C. Shell 层（`ShellController.h/.cpp`）**

- 新增结构 `PendingWebFileRequest { QPointer<WebView2Engine> engine; QString inputId; bool multiple; QString accept; }` 与队列（目前 `openPicker` 是单请求且会 cancel 上一个；网页连续触发时应排队或对第二个请求回 `cancelFileInput`）。
- `acceptToFilter(accept)` 纯函数（放 `Omnibox`/`NavigationRules` 或新 `FileAccept`，需单测）：
  - 空 / `*/*` / `*` → `*.*`；
  - `image/*` → `*.png;*.jpg;*.jpeg;*.gif;*.webp;*.bmp;*.svg;*.avif`；`audio/*` → `*.mp3;*.wav;*.flac;*.aac;*.ogg;*.m4a`；`video/*` → `*.mp4;*.webm;*.mkv;*.mov;*.avi`；
  - `application/pdf` → `*.pdf`；`text/*` → `*.txt;*.csv;*.md;*.json;*.html`（或按已知扩展名）；
  - `.ext` / `*.ext` / `ext` → `*.ext`（原样保留下划线）；
  - 混合多项用 `;` 连接并去重；未知 MIME 忽略；`accept` 里含 `.` 扩展名优先精确匹配。
- `fileInputRequested` 槽：校验手势/长度后调 `openPicker("open", "选择文件"（multiple 时可 "选择文件（可多选）"）, filter, "", "", "", purpose="webFile")`。
- `openPicker` 增加 `bool multi = false`（默认 false 不改现有 5 个调用点）设 `TenderPickerClient::Request.multi`；`ShellController` 记录 `m_pickerMulti`。
- 结果：
  - `ok` → 读文件（`QFileInfo` 校验存在/非目录）；单/多文件全部读入并组装 `[{name, mime, b64}]`（MIME 按扩展名表：png/jpg/webp/gif/svg/pdf/txt/csv/json/mp4/mp3/zip… 未知用 `application/octet-stream`）；调 `engine->deliverFiles(inputId, files)`；
  - `cancelled` → `engine->cancelFileInput(inputId)`，**不**回退/重弹；
  - `busy` / `locked` / `unavailable` / `error` → 回退本地 `SaveFileDialog`（open 模式；目前单选，见 18.4 Breezer 配套）。
- `acceptPickerPath` / `saveDialogConfirm` 之后的 purpose 分支加 `webFile`；本地回退对话框确认后同样走读文件 → 回填。
- 文件大小/数量上限：建议单文件、整批均可配置（如单文件 ≤ 64 MiB、总 ≤ 128 MiB、数量 ≤ 20）；超限 `showStatus("文件过大，已取消上传")` 并发 `cancelFileInput`。base64 整批一次 `ExecuteScript` 之前先实测字符串大小（Qt WebView2 CDP `ExecuteScript` 大字符串开销）。
- 安全：回填只允许 `ok` 路径；不把网页提供的 `accept` 当路径/命令；`postMessage` 来自页面不可信，要校验 `id` 为我们刚生成的格式、同一时间只接受 1 个 pending；对 `webkitdirectory` 不拦截。

**D. 多文件回填细节**

- `files` 数组顺序 = 用户选择顺序 = `Tender paths[]` 顺序；`DataTransfer.items.add` 按该顺序；页面 `input.files` 顺序一致。
- 一批文件必须**一次性**赋给 `input.files` 并只派发一次 `change`（分次赋值会覆盖 `input.files`）。
- `input.multiple == false` 时 Breezer 强制 `multi=false`；Tender 返回多路径（若错配）只取第一个并提示。

### 18.4 多文件修改建议

#### A. Tender 侧（Picker API v1 扩展，保持 `v=1` 向后兼容）

`multi:true` 以前固定报错，放开它属于向后兼容扩展（旧客户端发送 true 只会从 error 变成 ok）；`paths` 已是数组，响应形状无需改。

1. **`src/core/PickerIpcService.cpp`**
   - `parseRequest`（`:210-211`）：删除一律拒绝；读取 `multi`（若存在必须为 bool，否则 `invalid field type`）；`req.multi = multi`（替换 `:261` 的 `req.multi = false`）。
   - 限制：`multi=true` 仅允许 `mode == "open"`；在 `ShellController::handlePickerIpcRequest`（或 parseRequest 传 mode 后）对 `folder`/`save` 返回 `error: "multi-select is only supported in open mode"`；同时保留旧错误串 `multi-select is not supported` 仅作兼容说明（可选）。
   - 数量/大小：建议 `kMaxMultiPaths = 100`（超出 `error: "too many files"`）；单行响应仍走 64KiB 请求上限不变（响应可略大；`sendAndClose` 无硬上限，文档注明）。
2. **`src/core/FilePickerService.h/.cpp`**
   - 新增 `Q_PROPERTY(bool multi READ multi NOTIFY modeChanged)` + `bool m_multi=false`；`open` 入口增加 `setMulti(bool)`（其他 mode 强制 false；`saveFile`/`pickFolder` 忽略）。
   - `selectRow(int row, bool ctrl, bool shift)`（`:1243`）：
     - 非 multi 保持 `selectOnly(row)`；
     - multi：`shift` 且存在 anchor → `m_model.selectRange(anchor, row, true)`；`ctrl` → 以 `m_model.selectedPaths()` 为集合切换当前项 path（`selectPaths(newList)`）；普通点击 `selectOnly(row)` 并更新 `m_anchorRow=row`；文件夹/不可选条目按现有 `entrySelectable` 忽略；
     - 保持 `m_selectedPath` 与 `selectedPath()` 兼容（多选时返回首个/当前项）。
   - 新增 `QStringList selectedPathsOrdered() const`：按 `m_model.entries()` 顺序收集 `selectedPaths()` 中属于当前目录且可选的**非目录**文件（当前 `selectedPath()` 就是遍历 entries 保持顺序，`FileListModel::selectedPaths()` 是 `QSet` 无序，别直接返回）。
   - `selectAll()`（`:1283`）：multi 时选中当前目录所有 `entrySelectable` 文件；`clearSelection` 不动。
   - `accept()`（`:1091`）：multi 时 `paths = selectedPathsOrdered()`，空则不接受；emit 新信号 `pickedMany(const QStringList &paths)`（保留现有 `picked(QString)` 给单选调用方与测试；或者统一改 `picked(QStringList)` 并全量更新调用点——推荐新增信号，改动最小）。双参 `confirmEnabled()` 同步：multi 时 `!selectedPathsOrdered().isEmpty()`；`statusText()` 已显示「已选 N 项」可复用；`activateRow` 双击文件时若多选了则按当前选择接受，否则 `selectOnly+accept`（目录仍导航）。
   - `loadDirectory/navigate/back/forward/up`：清空 anchor、按现有逻辑清 model 选择。
3. **`src/shell/ShellController.cpp`（Tender）**
   - `openPickerInternal`（声明 `ShellController.h:696`，实现 `.cpp:2114`）追加 `bool multi=false` 形参，存入 `m_pickerMulti`；传给 `FilePickerService::setMulti()`；`handlePickerIpcRequest:2226` 传入 `request.multi`。
   - 连接 `FilePickerService::pickedMany` → 新 `handlePickerResultMany(const QStringList &paths)`：API requester 时 `m_pickerIpc->finish("ok", paths, "")`；非 API 路径通常单文件保留原行为（取 `paths.first()` 或按 requester 分支）。
   - `handlePickerResult(bool, const QString &path)` 保持给单选；multi 专用分支走 `handlePickerResultMany`，并同步清理 `m_pickerRequester/context/window`（复用同一收尾逻辑，抽 `finishPickerWindow()`）。
4. **`qml/FilePickerWindow.qml`**
   - 网格 delegate 已传 `ctrl/shift`（`:834-838`），无需改事件接线；确认 `cardSlot.selected` 随 `selectionChanged` 刷新（模型 role 已存在）。
   - 主按钮文案：multi 时 `Picker.selectedCount > 1 ? "打开 N 项" : "打开"`（当前绑定 `Picker.primaryText`）；状态栏/提示补「Ctrl/Shift 多选，Ctrl+A 全选」；若有快捷键区绑定 `Picker.selectAll()`。
   - 保存模式文件名单逻辑不受影响（multi 仅 open）。
5. **`docs/PICKER-API.md`**
   - §2 表 `multi`：「`true` 仅 `mode=open` 有效；`save/folder` 传 true 返回 `error: multi-select is only supported in open mode`；默认 false；最多 100 个」；
   - §2.2/§3 `paths`：`ok` 时长度 1..N（N=多选数），顺序为用户选择顺序（= 点击/Shift 范围/全选的展示顺序）；`cancelled` 空；
   - §5 示例、§6 错误清单（删/替换 `multi-select is not supported`）、§7「v1 多选扩展」兼容性说明、§8 限制表把「单选」改为「open 支持多选，save/folder 单选」。
6. **Tender 测试**（`Tender/tests/test_core.cpp` 里 picker 段，`QSignalSpy pickedSpy` 在 ~4144 起）：
   - `parseRequest`：`multi:true` + `open` 通过；`save`/`folder` + true 报错；`multi` 非 bool 报错；
   - `makeResponse`：多路径 `paths` 顺序与反斜杠转换；
   - `FilePickerService`：multi 下 Ctrl 切换、Shift 范围、全选、过滤（不匹配文件不可选）、`pickedMany` 顺序、取消清空；单选模式回归（现有测试不破）；
   - `ShellController` API 路径：`finish("ok", {p1,p2})` 响应 JSON；
   - probe/scratch：`Tender.exe --allow-multiple --picker-ipc-name <name>` 起实例，用 Breezer 或 Python `QLocalSocket` 客户端发 `multi:true` 验证回包（注意 scratch 实例必须显式给 `--picker-ipc-name`，见 PICKER-API §7）。

#### B. Breezer 侧配套（多文件）

1. `src/core/TenderPickerClient.h/.cpp`：`Request.multi` 已存在/已序列化，无需新增字段；**信号改为携带列表**：`finished(const QString &result, const QStringList &paths, const QString &error)`（`parseResponse` 已产出 `QStringList`，改 `pick()` 处 `paths.first()` 截断为直接传 `paths`；`busy` 分支传 `{}`）；更新 `ShellController` 两处连接（`:884` 等）与 `TenderPickerClient` 单测（`tenderPickerClientProtocol` 里若干 `finished` 断言改为 `QStringList` / 取 first）。
2. `ShellController::openPicker` 增加 `bool multi=false` 参数；`req.multi = multi && mode=="open"`；`m_pickerMulti`；`m_saveDialogMulti` 传给本地回退。
3. 结果处理改 `QStringList`：purpose=`webFile` 时逐路径读文件、全部打包回填；其余 purpose 取 `paths.value(0)` 保持原逻辑。
4. 本地回退 `qml/SaveFileDialog.qml`：多文件请求时若 Tender 不可用，短期可降级单文件（提示"当前选择器仅支持单选"），或后续加 Ctrl/Shift 多选（`open` 模式列表选择集合）——建议先记 TODO，不阻塞 Tender 多选主路径。
5. `docs/HANDOFF.md` 已在本节记录；实现后更新本文件与 `docs/UIUX.md`。

### 18.5 验收配方（实现后）

**Breezer（本机测试页 `file-input.html`，本地 http.server）**
- `<input type=file id=f1>` 点击 → 弹 Tender 选择器（scratch Tender：`Tender.exe --allow-multiple --picker-ipc-name Breezer.TestPicker` + Breezer `--tender-picker-ipc Breezer.TestPicker`）；选 1 文件 → 页面 `f1.files.length==1`、`name/size/type` 与真实文件一致、`change` 回调输出文件名；`input.value` 清空后重选仍生效。
- `<label for=f2>` + 隐藏 input、以及 `<button onclick="f3.click()">` 同样被接管；`accept=".png,image/jpeg"` → Tender filter 只允许对应扩展名；`multiple` input → Tender 选择器可多选，回填 `files.length==N` 且顺序一致；`webkitdirectory` 不拦截（走原生）；`showOpenFilePicker()` 站点明确不支持（保留 WebView2 行为）。
- 取消：Tender 回 `cancelled` → 不弹本地回退、不重复弹；Tender 未启动/`busy`/`locked` → 回退本地 `SaveFileDialog` 单选（提示）；文件超大 → 状态条提示、不产生空 `input.files`。
- 防循环：页面脚本无用户手势 `input.click()` → 不弹（`userActivation.isActive` 为 false）。
- 回归：`BreezerTests` 全绿；原有 5 个 `openPicker` 调用点（密码 CSV/ Cookie/ Ctrl+O / 路由路径 / 图片另存到）不受影响。

**Tender 多选**
- `ctest`/`test_core` 全绿；scratch 实例 `multi:true` + `mode=open` 回 `{"result":"ok","paths":["...","..."]}` 顺序正确；`mode=save`/`folder` + `multi:true` 回 error；UI Ctrl 点击/Shift 范围/Ctrl+A + 双击/按钮接受；`statusText` 显示已选数量。

### 18.6 明确不支持 / 限制（实现前对用户说清）

- `showOpenFilePicker()`（File System Access API）：无法伪造 `FileSystemFileHandle`，回填不了；保留 WebView2 行为/不支持。
- `<input webkitdirectory>` 文件夹上传：`webkitRelativePath` 只读，无法伪造 → 放行原生。
- 站点若检查 `event.isTrusted` 或依赖原生 `click` 路径，可能不认 synthetic `change`；大多数上传组件（`input.files` + `change`）可工作。
- 拖拽上传（drop 文件）不是 `input[type=file]` 点击，不在此方案范围；`<input type=file>` 的 `capture`（摄像头直采）忽略。
- base64 回填受 `ExecuteScript` 字符串大小/内存限制，超大视频需另做 `LocalStaticServer` fetch（站点 CSP `connect-src` 可能拦 localhost）。
- Breezer 本地回退 `SaveFileDialog.qml` 仍单选（多选需另加）。

### 18.7 涉及文件清单（预计）

```
Breezer:
  src/engine/WebView2Engine.cpp        kContextMenuDomProbe 增加 file input 拦截/回填 API；WebMessageReceived 处理 filePickerRequest；deliverFiles/cancelFileInput
  src/engine/BrowserEngine.h           +fileInputRequested 信号
  src/shell/ShellController.{h,cpp}    PendingWebFileRequest 队列；acceptToFilter；openPicker multi 参数；purpose=webFile 结果处理与回填；本地回退
  src/core/TenderPickerClient.{h,cpp}  finished 信号改 QStringList；pick() 保留完整 paths
  src/core/Omnibox.{h,cpp} 或新文件    acceptToFilter 纯函数 + 单测
  qml/SaveFileDialog.qml               （可选/短期）多选降级提示
  tests/test_core.cpp                  +acceptToFilter、+picker multi 响应/回退、+Breezer 协议路径

Tender:
  src/core/PickerIpcService.cpp        parseRequest 支持 multi(bool, 仅 open)、req.multi 透传、上限
  src/core/FilePickerService.{h,cpp}   multi 属性、selectRow ctrl/shift、selectedPathsOrdered、selectAll、accept/pickedMany、confirmEnabled/statusText
  src/shell/ShellController.{h,cpp}    openPickerInternal 加 multi；handlePickerIpcRequest 透传/校验；handlePickerResultMany → finish(ok, paths)
  qml/FilePickerWindow.qml             多选状态/按钮文案/全选快捷键/提示
  docs/PICKER-API.md                   multi 语义、paths 多元素、错误表、兼容说明
  tests/test_core.cpp                  picker multi 用例 + 回归
```

---

## 19. 2026-12-26 第六轮：网页 `input[type=file]` 接入 Tender Picker（单/多选，两侧实现）

### 19.1 实现

- **Tender 侧**（保持 Picker API `v=1` 向后兼容）：
  - `src/core/PickerIpcService.cpp`：`multi` 支持 bool（存在时必须为 bool，否则 `invalid field type`）；仅 `mode=open` 允许 `true`，`save`/`folder` 返回 `multi-select is only supported in open mode`；`req.multi` 透传；`PickerIpcService::MaxMultiPaths = 100`（Shell 处理结果时超过返回 `error: too many files`）。
  - `src/core/FilePickerService.{h,cpp}`：新增 `multi` 属性（仅 open 类模式生效，save/pickFolder 忽略）、`m_anchorRow`、`selectedPathsOrdered()`（按当前列表顺序返回可选非目录文件）、`pickedMany(QStringList)` 信号；`selectRow(row, ctrl, shift)` 支持 Ctrl 切换 / Shift 从 anchor 范围选择 / 普通点击重设 anchor；`selectAll()` 全选当前目录通过 filter 的文件；`activateRow` 在多选且当前项已选时按当前选择接受；`primaryText` 多选 >1 时显示「打开 N 项」；`statusText` 追加「Ctrl/Shift 多选，Ctrl+A 全选」；`confirmPath` 多选返回首个路径（`confirmEnabled`/预览兼容）。`primaryText` 的 NOTIFY 改为 `selectionChanged`（open 时也 emit）。
  - `src/shell/ShellController.{h,cpp}`：`openPickerInternal(..., bool multi = false)` 透传；`handlePickerIpcRequest` 传 `request.multi`；连接 `pickedMany` → `handlePickerResultMany(paths)`（API requester 时 `finish("ok", paths)`，超 100 报 `too many files`，同样 fadeOutHide + 归还前台）；`handlePickerResult` 清 `m_pickerMulti`。
  - `qml/FilePickerWindow.qml`：`Shortcut Ctrl+A`（multi && !historyView && !filterInput → `Picker.selectAll()`；filter/save 输入框有焦点时不抢）。
  - `docs/PICKER-API.md`：更新 `multi` 语义、`paths` 1..N、错误文本、限制与测试说明。
- **Breezer 侧**：
  - 新增 `src/core/FileAccept.{h,cpp}`：`acceptToFilter(accept)`（image/audio/video/text/* 组、常见 MIME、`.ext`/`*.ext`/裸扩展名、去重、未知 MIME 忽略、空/`*/*` → `*.*`，支持逗号/分号分隔）；`mimeForFileName`。
  - `BrowserEngine.h`：新增 `fileInputRequested(inputId, multiple, accept)` 信号与 `deliverFiles(inputId, files)` / `cancelFileInput(inputId)` 虚方法。
  - `WebView2Engine.cpp`：文档探针追加 capture 阶段 click 拦截（命中 `input[type=file]` 及 `<label for>`/嵌套 label，`input.click()` 用户在 gesture 内同样拦截；`navigator.userActivation` 非活跃不拦截；`webkitdirectory` 放行）；生成 `bf...` id、登记 `window.__breezerFileInputs[id]`、postMessage `filePickerRequest`。`__breezerDeliverFiles(id, files)` 将 base64 还原为 `File[]` → `DataTransfer` 一次赋给 `input.files` → 派发 `input`/`change`；`__breezerCancelFileInput(id)` 清理。`WebMessageReceived` 仅接受 id 正则 `^bf[a-z0-9]{4,32}$` 且 accept ≤500 的消息并校验后 emit。`deliverFiles`/`cancelFileInput` 经 ExecuteScript 调用页面函数并用 `decodeExecuteScriptResult` 记录非 `ok` 结果。
  - `TenderPickerClient.{h,cpp}`：`finished` 信号改为 `QStringList paths`（`parseResponse` 已解析完整数组，`pick()` 不再取 first）；超时/错误/取消/忙碌传空列表。
  - `ShellController.{h,cpp}`：`PendingWebFileRequest` 队列（最多 8 个 pending，超出 cancel 并提示）；`onFileInputRequested` 只接受 active tab；`processNextWebFileRequest` 在无 pending picker/本地对话框时复用 `openPicker(..., purpose="webFile", multi=req.multiple)`；`openPicker` 新增 `multi` 参数并写 `req.multi`；替换旧 pending picker 时若旧 purpose=webFile 会 cancel 页面映射并继续队列；`onTenderPickerFinished` 改 `QStringList`（save 取 first，webFile 走 `deliverWebFiles(paths)`）；本地 `SaveFileDialog` 回退保持单选并在多选时 `showStatus` 提示，取消/确认都接 `webFile`；上限 20 个 / 单 64 MiB / 总 128 MiB，超限给状态条提示并 cancelFileInput；读取失败 / 不可用同样 cancel；`deliverWebFiles` 按 paths 顺序打包 `{name,mime,b64}`（非 multiple 强制只取 1 个）；`shutdown` 取消 pending 与队列。
  - `CMakeLists.txt`、`tests/test_core.cpp`：新增 `FileAccept` 源与 `fileAcceptHelpers` 测试；`tenderPickerClientProtocol` 适配列表信号并增加 multi 响应；`BreezerTests` 51 passed。
  - `tools/package.ps1` 重新打包 `dist/Breezer.exe`。

### 19.2 验证（2026-12-26）

- 构建：Breezer `cmake --build --preset windows-msvc-release --target Breezer BreezerTests --parallel 8` 通过；Tender `--target Tender TenderTests` 通过。
- 单测：`BreezerTests.exe -platform offscreen` → **51 passed, 0 failed**；Tender `ctest --preset windows-msvc-release --output-on-failure` → **2/2 passed**（core 50.26s + tokens）。
- Tender picker 真机 IPC（scratch dist 副本 + 新 exe，`--picker-ipc-name Tender.Picker.WebFileTest`；结果 `docs/shots/m10-web-file-picker-e2e.json`）：
  - `multi:true, mode=open, filter=*.txt, startDir=files`：选择器 Ctrl+A + Enter → `result=ok`、`paths=[a.txt, b.txt]`（c.png 被 filter 排除）。
  - `multi:true, mode=save` → `error: multi-select is only supported in open mode`；`multi:"yes"` → `error: invalid field type`。
  - 多选 picker Esc → `result=cancelled`、paths 空。
- Breezer 真机网页流程（`dist/Breezer.exe --config-dir scratch --allow-multiple --tender-picker-ipc Tender.Picker.WebFileTest` + 本地 HTTP 页面，150% DPI，真实 OS 点击与真实 Tender 选择器；结果同上 JSON）：
  - `input[type=file]` 单文件 → 选 a.txt → 页面 `files.length=1, name=a.txt, size=5, type=text/plain, change=1`。
  - `multiple accept=".txt"` → 选择器标题「选择文件（可多选）」→ Ctrl+A + Enter → `files=[a.txt, b.txt]` 顺序一致、change=1。
  - `<label for>` + 隐藏 input `accept="image/*"` → 选择器只列 c.png → `type=image/png`（验证 accept→filter 与 MIME 推断）。
  - 按钮触发 `input.click()`（用户手势内）→ 同样被拦截并回填。
  - Esc 取消 → 页面无 change 事件；再次点击同一 input 重新选择 → 正常触发第 2 次 change（`events=2`，映射清理正确）。
- 部署：Breezer `dist/Breezer.exe` 已重新打包；Tender 按自动部署规则重启 `dist/Tender.exe`（pid 5088 Responding，SHA256 与 build 一致 `EA9E36FB...`）。
- 缩略图核查：有效 PNG（`real.png` 64×64）在 Tender 文件选择器中正常显示缩略图；测试夹具 `c.png` 只有 `PNGDATA` 7 字节并非合法 PNG，因此回退通用图片图标，属测试数据问题而非缺陷。

### 19.3 已知限制

- Tender 不可用 / busy / locked / error 时回退 Breezer 本地 `SaveFileDialog`（仍单选；多选请求会提示仅支持单选并回填 1 个文件）。
- `<input webkitdirectory>` 放行原生；`showOpenFilePicker()` 无法伪造 FileSystemFileHandle 不在范围；拖拽上传不是 input 点击；`capture` 属性忽略。
- 回填走 base64 + ExecuteScript，限制：最多 20 个文件、单文件 ≤64 MiB、总 ≤128 MiB；超大文件会提示并取消上传（未走 LocalStaticServer fetch）。
- 页面用脚本在无用户手势时 `input.click()` 时 `navigator.userActivation.isActive=false`，探针不拦截（保留原生/浏览器默认行为）。
- 站点若校验 `event.isTrusted` 或依赖原生 click 路径，可能不认 synthetic change；拖拽上传不在范围。
- Tender 多选上限 100 个（API 结果超出报 `too many files`）；Ctrl+A 仅当前目录通过 filter 的文件。

---

## 20. 2026-12-26 第七轮：最小化动效修复 + 窗壳沉淀 + 公开仓库

### 20.1 最小化动画（WindowShell 沉淀类）

- 问题：用户报告最小化无动效，补上后又出现「最小化闪一下」。
- 根因：
  1. `WindowShell.minimizeWindow()` 原条件 `shell.visibility !== Window.Windowed` 会直接跳过**最大化/全屏**窗口（最大化时 visibility 是 `Window.Maximized`），没有淡出。
  2. Win+Down / 任务栏点击 / shell 谓词走原生 `WM_SYSCOMMAND SC_MINIMIZE`，不经过 QML `minimizeWindow()`；`snapWindow("down")` 也直接 `showMinimized()`。
  3. `minimizeOpacityAnim.onFinished` 先 `shell.opacity = 1` 再 `showMinimized()`，导致淡到 0 后先画一帧不透明窗口再最小化 → 用户看到的「闪一下」。Tender 的 `FileWindow.qml` / `FeelWindow.qml` 的做法是：`surface.opacity/scale` 淡出，最小化态保持 0，不在 `showMinimized()` 前恢复 1；恢复时 `playOpen(true)` 从 0 淡入。
- 修法（全部落在沉淀类 `qml/WindowShell.qml` 及宿主统一 native filter）：
  - `minimizeWindow()` 仅排除 `visibility === Window.Minimized`（最大化/贴靠窗口同样淡出）；不满足条件时显式 `opacity = 1` 后 `showMinimized()`。
  - `minimizeOpacityAnim` 160ms InCubic 淡出至 0，`onFinished` 只 `showMinimized()`，**不再把 opacity 重置为 1**。
  - `onVisibilityChanged`：进入 Minimized 时若 opacity > 0（原生最小化/无动画路径）停止所有淡入淡出并设为 0；恢复到 `Windowed` / `Maximized` / `FullScreen` 时统一 `playOpenAnimation()` 从 0 淡入 180ms。
  - `snapWindow("down")` 改调 `minimizeWindow()`。
  - `ShellController.cpp` 的 `CloseEventFilter` 拦截主窗 `WM_SYSCOMMAND SC_MINIMIZE`（`wParam & 0xFFF0 == SC_MINIMIZE`），转调 QML `minimizeWindow()` 并消费消息，Win+Down / 任务栏点击 / 系统谓词全部走同一淡出。
  - `WindowShell.qml` 头部注释写清宿主约定：原生最小化入口必须转调 `minimizeWindow()`。
  - 后续补充：用户反馈「最小化又没动效」的第二个来源在 Tender 侧——自绘任务栏点击外部窗口按钮和 Win+D 显示桌面走的是 `WindowTracker::minimizeWindow(hwnd)` → `ShowWindow(SW_MINIMIZE)`，不会经过 Breezer 的 `WM_SYSCOMMAND SC_MINIMIZE` 拦截；已把 Tender 的 `WindowTracker::minimizeWindow` 改为 `PostMessageW(hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0)`（失败才回退 `ShowWindow`），并在任务栏点击/显示桌面后延迟 260ms 刷新 tracker。Tender 提交 `a4e2e3e`；重新构建/ctest 2/2/部署 `dist/Tender.exe`（pid 重启）。
- 实测（scratch dist 副本 + 新 exe，150% DPI，窗口 alpha 采样，`docs/shots/m10-minimize-animation.json`）：
  - 普通窗口原生 `SC_MINIMIZE`：IsIconic 168.1ms，alpha 255→…→49→0，dip 后最高 49（无回弹 255）：无闪。
  - 最大化窗口点 QML 最小化按钮：IsIconic 127.1ms，alpha 到 0 后保持，dip 后最高 49。
  - 普通窗口点 QML 按钮：162.7ms，无回弹。
  - 恢复（Windowed / Maximized）：alpha 0→62→116→…→255，约 160–190ms 淡入。
- 单测：`BreezerTests -platform offscreen` 51 passed。

### 20.2 公开仓库与文档

- 新增 `README.md`（中文为主 + 简介、功能、构建、与 Tender 关系、文档链接、MIT）与 `LICENSE`（MIT, Copyright (c) 2026 Blinvo）。
- 路径改名：本机项目目录由 `useful\TenderBrowser` 改为 `useful\Breezer`；CMake 缓存 `build/release` 因旧路径失效已重建；`tools/package.ps1` 以源码根为基准无需改。
- 推送目标：`https://github.com/Offblink/Breezer`（空仓 / `main`，MIT metadata）。
- Tender README 的「友情项目」表新增 Breezer 条目。

---

## 21. 2026-12-26：HTML5 全屏后页面失焦修复

### 21.1 问题与根因

- 用户报告：Breezer 打开 B 站，视频全屏后键盘无响应，鼠标点击一次页面后才恢复。
- 实测（本地全屏测试页 + 真实 B 站）：点击全屏后页面收到 `fullscreenchange`，随后 `focusout` / `window-blur`；`GetGUIThreadInfo.hwndFocus` 从 `msedgewebview2.exe` 的 `Chrome_WidgetWin_1` 退回 `Qt683QWindowIcon` 顶层窗（顶层仍是 foreground），所有按键被顶层吞掉。
- 根因：`ShellController::setFullScreenInternal()` 调 `QWindow::showFullScreen()` / `showNormal()` 后，Qt/Win32 的窗口状态切换把焦点移回顶层窗口，WebView2 controller 没有重新 `MoveFocus`。

### 21.2 修法

- `BrowserEngine` 新增纯虚 `focus()`；`WebView2Engine::focus()` 调 `ICoreWebView2Controller::MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC)`。
- `ShellController::setFullScreenInternal()` 在进入/退出全屏后通过 `QTimer::singleShot(0)` 与 60ms 延时调用 `refocusActiveContent()`：必要时 `raise` / `requestActivate`，并对当前网页标签调用 `engine->focus()`（内部页/最小化窗口跳过）。

### 21.3 验证

- 单测：`BreezerTests.exe -platform offscreen` → **51 passed, 0 failed**。
- 本地测试页（真实 OS 点击全屏按钮）：修复前 `hwndFocus` 为 `Qt683QWindowIcon`、`keydown=0`；修复后 `hwndFocus` 为 `msedgewebview2.exe Chrome_WidgetWin_1`，发 `A` 后页面 `keydown=1`。
- B 站真实视频（`BV1mSUez2Epe`，真实 OS 点击全屏按钮）：全屏后 `foreground=Breezer`、`hwndFocus=msedgewebview2.exe`、`document.fullscreenElement=DIV.bpx-player-container`、`hasFocus=true`；立即发 Space 后视频 `paused=false→true`；发 Esc 退出全屏后窗口恢复 `[159,54,2079,1284]`（150% DPI，逻辑 1280×820），焦点仍在 WebView2，`fs=null`。
- `tools/package.ps1` 重新打包 `dist/Breezer.exe`，SHA256 `599fe9eb61310a9eb3567c3d63c75a6a23724d8db726ef1c439e33b58a99592b`。

---

## 22. 2026-12-26：PDF 处理程序注册（默认打开受 UCPD 限制）

### 22.1 需求与实测结论

- 需求：让 Breezer 能打开 `.pdf` 并接管默认打开。
- 实现过程中实测（本机 build 26300，`UCPD` 服务 / `system32\drivers\UCPD.sys` 运行中）：
  - 普通进程对 `.pdf` 的 `UserChoice` / `UserChoiceLatest` 执行 `RegSetValueEx` 返回 `ERROR_ACCESS_DENIED`（5）；`UserChoiceLatest\ProgId` 同样被拒（其它扩展名如 `.png` 可写）。
  - `IApplicationAssociationRegistration::SetAppAsDefault("Breezer", ".pdf", AT_FILEEXTENSION)` 返回 `S_OK`，但有效默认仍为 `MSEdgePDF`，无实际变化。
  - 删除 `UserChoice*` 并写 `HKCU\Software\Classes\.pdf` 默认 ProgID 后，Shell 打开 `.pdf` 仍走 Edge，且系统自动修复 `UserChoiceLatest` 回 `MSEdgePDF`。
  - 结论：Windows 11 的 User Choice Protection Driver 阻止程序静默接管 `.pdf` 默认；只能注册处理程序并引导用户在系统设置中确认。不关闭 UCPD、不绕过系统保护。
- 曾短暂落地 `PdfAssociation`（移植 Tender `UserChoiceLatestHash`）尝试直接写哈希，因上述原因在本机不可用且触发回滚失败风险，已移除；不要恢复该路径。

### 22.2 最终实现

- `src/core/DefaultBrowser.{h,cpp}`：
  - 新增 `Breezer.pdf` ProgID 注册：`Software\Classes\Breezer.pdf`、`FriendlyTypeName=Breezer PDF 文档`、图标与 `shell\open\command`；
  - `Capabilities\FileAssociations\.pdf = Breezer.pdf`、`Software\Classes\.pdf\OpenWithProgids\Breezer.pdf`（恒声明，进入「打开方式」与系统设置候选项）；
  - `--register-assoc` / 启动幂等注册包含 `.pdf`；`unregisterAll` 清理自建的 PDF ProgID/声明（不碰用户 `UserChoice`）；
  - `probe` 增加 `pdfProgIdExists` / `pdfCommandMatches` / `pdfCommand` / `pdfAssociationDeclared` / `pdfUserChoice` / `pdfUserChoiceLatest` / `pdfDefaultProgId` / `pdfDefault`（当前默认优先读 `UserChoiceLatest\ProgId\ProgId`，再读 legacy `UserChoice`，最后读 HKCU `.pdf` 类默认）。
- `ShellController`：`pdfDefault` 属性（随 `refreshDefaultBrowser()` 更新；窗口重新激活时刷新）与 `openPdfDefaultSettings()`；不写 UserChoice。
- `qml/SettingsPage.qml`：「默认浏览器」卡片新增「当前默认 PDF：Breezer / 当前默认 PDF 不是 Breezer」与「设为默认 PDF…」按钮（打开 `ms-settings:defaultapps?registeredAppUser=Breezer`）。
- `src/main.cpp`：`--register-assoc` / `--assoc-probe` 覆盖 PDF；`--open` 帮助文案说明支持本地 PDF。

### 22.3 验证

- 单测：`BreezerTests.exe -platform offscreen` → **51 passed, 0 failed**（`defaultBrowserRegistrationAndProbe` 覆盖 `Breezer.pdf` 注册、OpenWith、PDF 默认状态探测）。
- `dist/Breezer.exe --register-assoc` → `registered=true`，`pdfProgIdExists=true`、`pdfCommandMatches=true`、`pdfCommand="...\dist\Breezer.exe" --open "%1"`、`pdfAssociationDeclared=true`；当前 `pdfDefaultProgId=MSEdgePDF`、`pdfDefault=false`。
- `dist/Breezer.exe --open C:\tmp\...\test.pdf --eval-file ...` → `contentType=application/pdf`、`readyState=complete`，经 `LocalStaticServer` 由 WebView2 内置 PDF 查看器打开。
- 清理：实验期间改动的 `.pdf` 注册表已恢复为 `MSEdgePDF`（`UserChoiceLatest\ProgId=MSEdgePDF`，有效 hash 由系统生成）；`HKCU\Software\Classes\.pdf` 仅保留 `OpenWithProgids\Breezer.pdf`；无 `pdf-association.json` 残留。
- `tools/package.ps1` 重新打包 `dist/Breezer.exe`，SHA256 `60685306b999ab603e85edbb287d6b7e04a1727e7dcc4ec66e3ae449c11ca22a`。

---

## 23. 2026-12-26：强调色开关圆钮颜色修复（`on*` 属性名绑定被 QML 跳过）

### 23.1 问题与根因

- 用户报告：强调色为紫色时，开关中间圆钮在紫色轨道上呈黑色。
- 根因：`qml/Expressive.qml` 的 `readonly property color onAccentColor: contrastColor(accentColor)` 以 `on` + 大写字母开头。QML 把 `onXxx:` 当作信号处理器语法解析，**绑定从未执行**，`color` 属性保持默认值（不透明黑色 `#000000`）。因此 `contentPrimary`（开关圆钮色）恒为黑。
- 次要问题：该对比色原本对 `accentColor` 计算；但暗色模式下 `primary = Qt.lighter(accentColor, 1.55)` 才是实际轨道色，对原色计算会在部分浅轨道（如 indigo `#BC8CFF`）上仍给白字。

### 23.2 修法

- `qml/Expressive.qml`：`onAccentColor` 改名 `accentForeground`，并以 `contrastColor(primary)` 计算（与控件实际绘制的轨道色一致）；`contentPrimary` 的 custom accent 分支改用它。非自定义强调色（cobalt）分支保持原 M3 值。
- `qml/tender-ui.sha256` 更新为新哈希；`docs/UIUX.md` 同步属性名。
- 未改动 Tender 源文件。

### 23.3 验证

- 单测：`BreezerTests.exe -platform offscreen` → **51 passed, 0 failed**。
- QML 探针（Qt 6.8.3）：修复前 `onAccentColor #000000`；修复后 `accentForeground` 正常求值。
- 真机截图（scratch 配置 + PrintWindow，150% DPI）：
  - 浅色 + purple：轨道 `#7A3B7E`，圆钮 `#FFFFFF`（修复前 `#000000`）
  - 深色 + purple：轨道 `#BD5BC3`，圆钮 `#FFFFFF`
  - 深色 + indigo：轨道 `#BC8CFF`，圆钮 `#1D1B20`
  - 浅色 + amber：轨道 `#FFB900`，圆钮 `#1D1B20`
- `dist/Breezer.exe` 已更新，SHA256 `b86781cfd5d37871dd049847448817cc9e97b77683544fe74874868e89fdd9a2`（与 `build/release/Release/Breezer.exe` 一致）。

---

## 24. 2026-12-26：强调色体系 P0 + P1（对比度/tonal 容器/中性 chip/共享 ToggleSwitch）

### 24.1 改动

- **P0 · 对比度与一致性**
  - `qml/BookmarksPage.qml` / `qml/HistoryPage.qml` 搜索框焦点边框 `accentColor` → `primary`（与其余输入框一致）。
  - `qml/Expressive.qml`：
    - 新增 `luminance` / `contrastRatio` / `colorParts`（接受 QML color 与 `#RRGGBB`/`#AARRGGBB` 字符串）；
    - `contrastColor()` 改为对 `#1D1B20` 与 `#FFFFFF` 分别算真实 WCAG 对比度取高者（不再用 `lum > 0.36` 固定阈值）；
    - 自定义强调色 `primary = tunedPrimary(accentColor, dark)`：保持 HSL 色相，浅色压暗、暗色提亮（已够亮不洗白），保证对 `surfaceContainerHigh` 对比度 ≥ 3:1（循环步长 0.02，最多 40 步）。`accentColor` 原值不变（设置页色点仍显示原色）；cobalt 仍走 M3 固定值。
- **P1 · 容器色 / 中性 chip / 共享开关**
  - `primaryContainer` / `contentPrimaryContainer`（自定义强调色）改为 fixed-lightness tonal：`tonalContainer`（暗 L 0.28 / 亮 L 0.90，饱和度 = accentS*0.6+0.08，上限 0.85）、`tonalOnContainer`（暗 L 0.88 / 亮 L 0.22，饱和度 = accentS*0.85+0.05，上限 0.9）。
  - `secondaryContainer` / `tertiaryContainer` 退为「保留 M3 角色，当前 UI 不用」；原先固定紫的用途改中性或 accent：
    - `FaviconBadge.qml` 首字母块 → `surfaceContainerHigh` + `contentVariant`；
    - `BookmarksPage.qml` 文件夹 chip → `surfaceContainerHigh` + `contentVariant`；
    - `BrowserWindow.qml` 新建文件夹 / Toast 动作按钮 / 「全部下载」→ `surfaceContainerHigh`（hover `surfaceContainerHighest`）+ `content`；
    - `ViewSourcePage.qml` 「复制全部」→ 同上中性；
    - `RoutingPage.qml` 代理重启提示条 → `primaryContainer`/`contentPrimaryContainer`；规则动作 chip（`accent: true`）→ `primaryContainer`/`contentPrimaryContainer`。
  - 新增共享组件 `qml/ToggleSwitch.qml`（已加入 `CMakeLists.txt` `QML_FILES`），删除 `SettingsPage.qml` / `RoutingPage.qml` 内两份重复 `component ToggleSwitch`；增加 hover/press 叠色（`hover`/`press`）+ 滑块 1.06/1.10 缩放 + 滑块位移 150ms `OutCubic` + Tab 聚焦外圈 2px `primary` 焦点环 + Space/Enter 切换。
  - 顺带修复主按钮 hover 时 `primary` 底配 `contentPrimaryContainer` 字的低对比：`BookmarksPage`（新建/重命名/PrimaryButton）、`BrowserWindow` DialogBtn、`ErrorPage`、`RoutingPage` PrimaryButton、`SaveFileDialog`、`SettingsPage` 保存按钮，hover 时文字改 `contentPrimary`；`NavButton` 徽标（`primary` 底）文字改 `contentPrimary`。
  - 文档：`docs/UIUX.md` 更新强调色派生说明、favicon/neutral chip、Toggle 规格、路由 chip；`qml/tender-ui.sha256` 更新（`179C94EE…FC001`）。

### 24.2 验证

- qml.exe 探针（20 色 × 明暗，共 40 组）：`primary` 对 `surfaceContainerHigh` 最低 3.08（阈值 3）；`contentPrimary` 对 `primary` 最低 4.13；`primaryContainer` 对 `contentPrimaryContainer` 最低 4.56（阈值 4.5）；`primary` 与原 accent 色相漂移 < 0.02；`badCount=0`。
  - 样例：浅 purple primary `#7A3B7E` / pc `#ECDEED` / onpc `#4A244C`；浅 amber primary `#A87A00`；暗 purple primary `#BD7BC1` / pc `#5A325D` / onpc `#EAD5EB`；暗 indigo primary `#9447FF` / pc `#3F1778` / onpc `#DCC5FC`。
- 单测：`BreezerTests.exe -platform offscreen` → **51 passed, 0 failed**。
- 真机截图（scratch 配置 + DPI-aware PrintWindow，150% DPI）：浅 purple / 暗 purple / 浅 amber / 暗 indigo 四组，无 QML 报错：
  - 浅 purple：toggle 轨道 `#7A3B7E`、圆钮 `#FFFFFF`；内页选中 chip 浅紫灰；标签指示条 `#7A3B7E`。
  - 暗 purple：轨道 `#BD7BC1`、圆钮 `#1D1B20`。
  - 浅 amber：轨道 `#A87A00`、圆钮 `#1D1B20`（修复前轨道 `#FFB900` 与白底对比 1.64）。
  - 暗 indigo：轨道 `#9447FF`、圆钮 `#FFFFFF`。
- 共享 `ToggleSwitch`：qml.exe 隔离测试确认 MouseArea 点击触发 `toggled(true)`；真机渲染 checked/on 与 unchecked/off 均正常。
- `dist/Breezer.exe` 已更新：SHA256 `2646df24012c16a8260c79b06d1056c28e59e6b5ba4f05c11cb7989de22df5c6`（与 `build/release/Release/Breezer.exe` 一致）。用户实例当时在运行，以 rename-swap 部署，旧文件为 `dist/Breezer.exe.old`，关闭旧实例后可删。
- 未做（P2）：活动标签加 `withAlpha(primary, 0.10)` 底；强调色圆点 tooltip/选中对勾。

---

## 25. 2026-12-26：标题栏关闭按钮接入窗壳关闭动效（沉淀到 WindowShell 基类）

### 25.1 问题与根因

- 用户报告：点 Breezer 标题栏 × 关闭没有动效（窗口瞬间消失），要求把关闭动效沉淀进窗壳基类由派生窗口继承。
- 实测（scratch dist 副本 + `GetLayeredWindowAttributes` alpha 采样）：`WM_CLOSE` 走 `CloseEventFilter → handleCloseRequested → requestCloseWithAnimation → windowCloseRequested → playCloseAnimation`，alpha 255→0 约 160ms；而标题栏 × 的 `onClicked: win.close()` 直接 `QWindow::close()`，Windows 上直接销毁窗口、不发 `WM_CLOSE`，绕过了整个关闭流程——既没有淡出，也会跳过「有下载正在进行」的关闭确认。修复前采样：点击后 alpha 一直停在 255 直到窗口消失（约 154ms，无淡出）。

### 25.2 修法（基类沉淀）

- `qml/WindowShell.qml`（基类）：
  - 新增 `requestClose()`：标题栏关闭按钮/任何 QML 关闭入口统一调用；若 `host.handleCloseRequested` 存在则委派给宿主关闭流程（关闭确认 / 暂停下载），否则直接 `playCloseAnimation()`。
  - 基类自带 `Connections { target: shell.host; function onWindowCloseRequested() { shell.playCloseAnimation() } }`——宿主准备好淡出时发信号，派生窗口不再各自接线。
  - `completeCloseNow()`：宿主无 `completeClose` 时回落 `shell.close()`。
  - 顶部契约注释补充关闭流程说明（与最小化契约并列）。
- `qml/BrowserWindow.qml`（派生）：关闭按钮 `onClicked: win.close()` → `win.requestClose()`；删除 `Connections` 里重复的 `onWindowCloseRequested`。
- C++ 无需改动（`CloseEventFilter` / `handleCloseRequested` / `requestCloseWithAnimation` / `completeClose` 原样复用）。

### 25.3 验证（`docs/shots/m11-close-animation.json`）

- 单测：`BreezerTests -platform offscreen` → **51 passed, 0 failed**。
- 标题栏 ×（无下载）：alpha 255→253→247→236→218→193→155→105→45→0，约 130–160ms 淡出后退出，rc=0（修复前无淡出）。
- `WM_CLOSE`：仍然淡出（255→…→0，约 160ms），rc=0。
- 标题栏 × + 进行中下载 + `browser.confirmCloseWithDownloads=true`：弹出关闭确认（630×240 物理，居中）；Esc 取消后主窗 alpha 255、进程存活；再次 × →「仍要关闭」→ 淡出（约 200ms alpha 到 0）→ 暂停下载后进程退出（约 1.4s）。
- `dist/Breezer.exe` 已重新打包，SHA256 `9e1c592b0cae0c91be94a6650d26884fc3714842f17527a7b38863077af0ebb0`（与 `build/release/Release/Breezer.exe` 一致）。

---

## 26. 2026-12-26：鼠标拖边贴靠弹出 SnapAssist 候选框（沉淀到 WindowShell / WindowSnapDrag 基类）

### 26.1 需求与实现

- 用户口径：Tender 风格窗口在鼠标拖边贴靠时必须弹出「贴靠到另一侧」候选框，属于基类必须性质，不能在 BrowserWindow 单写。
- `qml/WindowShell.qml`：新增 `requestSnapAssist(direction)`（左右方向调用 `host.showSnapAssist(shell, direction)`）；`snapWindow()` 左右贴靠后同步调用；顶部契约注释补充候选框说明。
- `qml/WindowSnapDrag.qml`：`onReleased` 在 `left`/`right` 贴靠 `applySnapGeometry` 后调用 `targetWindow.requestSnapAssist(kind)`。
- `qml/SnapAssistWindow.qml`（新增，CMake `QML_FILES`）：`objectName: snapAssistWindow`，`title: "贴靠候选 — Breezer"`，`Qt.Tool|FramelessWindowHint|WindowStaysOnTopHint|NoDropShadowWindowHint`，`visibility: Hidden` + `PopFade` 入场；头部 52、卡片 x=12 / y=index*114 / h=108、缩略图占位卡内 (12,6) 172×96（面板逻辑坐标 (24, 52+i*114+6) 与 DWM 目标一致）；Keys ↑↓/Enter/Space/Esc、点击卡片确认。
- `ShellController`：`snapAssistItems` / `snapAssistIndex` 属性 + `showSnapAssist/move/select/commit/cancel`；每个窗口的 `QQmlApplicationEngine` 在首次贴靠时**懒加载** `SnapAssistWindow`（`ensureSnapAssistWindow()`），不在启动时创建隐藏面板；全局 `g_snapAssistHost` 保证同时只有一份面板；`shutdown` / 相关窗口关闭时 `hideSnapAssist(false)`。
- 候选顺序：其它 Breezer 窗口（含最小化，提交前 `showNormal()` 再 `applySnapGeometry`）→ `EnumWindows` 外部窗口（排除自身 PID、源窗口、不可见/cloaked/tool/owned/无标题/过小/shell 类；最多 8 项）。
- 外部窗口提交：`raiseWindowEx` → 60ms 后 `synthesizeWinArrow(true/false)`（`SendInput` SCANCODE + `dwExtraInfo=0x42524545`）让 Windows 持有原生贴靠/还原状态，失败重试 90ms 后回退 `SetWindowPos`（逻辑 × dpr）。
- 面板定时：4s 超时、160ms 焦点重试（同 Tender）；`Esc` 恢复源窗口前台。

### 26.2 验证（150% DPI，物理 2240×1400）

- 单测 `BreezerTests -platform offscreen`：**51 passed, 0 failed**。
- 真机（scratch `--config-dir`，两窗 + 外部 Tk 窗口）：
  - 标题条左拖：源窗贴左 `(0,0,1140,1340)`，面板出现在右半屏 `(1382,450,1958,888)` 且为前台；Enter 后第二 Breezer 窗贴右 `(1100,0,2240,1340)`、面板隐藏、目标前台。
  - 右拖：面板在左半屏 `(282,450,858,888)`；Esc 收面板且源窗保持右半屏并前台。
  - 外部 Tk 窗口为候选：Enter 后经注入 Win+Arrow 原生贴右 `(1110,0,2252,1338)`。
- 懒加载改动后复验（`snapcheck.py`）：初始窗 `(159,54,2079,1284)`；拖左 → 面板 `(1382,279,1958,1059)` 前台 → Enter 后目标贴右 `(1100,0,2240,1340)`、面板消失。

---

## 27. 2026-12-27：启动优化（隐藏期间构建 + 懒加载 SnapAssist / WebView2）

### 27.1 实测诊断

- `start()` 进入前（Qt 初始化/单实例探测）约 84–168ms；`start()` 内 settings/DB/路由/下载/会话加载合计仅 ~30–50ms；**主要耗时在首次 QML 加载（约 0.9–1.4s）与首帧前渲染（约 0.4–0.7s）**。
- 拆分解剖（Breezer 模块内临时探针，已移除）：`Item` 13ms、`Item+Text` 4ms、隐藏空 `Window` 57ms、首个 `Window+Text`（`SnapAssistWindow`）~540–1100ms；随后 `BrowserWindow` 仅 +50ms。`QFontDatabase::families()` 3–10ms、`QFontMetrics` 6–57ms、`QRawFont` 0ms；最小 `qml.exe` 对照：`Window+Rectangle` ~1.1–1.3s、`Window+Text` ~2.0–2.5s，说明剩余下限是 Qt Quick 在本机首次 Text/窗口初始化（Qt 自身行为，不是 Breezer 业务代码或隐藏对话框创建）。
- 原行为：QML 根 `visible: true`，窗口在 `loadFromModule` 期间就以 `(0,0,1920,1230)`、标题 `Breezer` 空窗口出现；约 1.5–1.7s 才设好几何/标题，约 2.1–2.3s 首帧真正可见（用户感知 3s+）。

### 27.2 改动

- `qml/WindowShell.qml` 基类默认 `visible: false`，`qml/BrowserWindow.qml` 移除 `visible: true`；`ShellController::start()` 在几何、标题、初始标签与 `extraTabs` 都设置完成后才 `m_window->show()`，并把 `playOpenAnimation` 的 `QTimer::singleShot(0)` 移到 show 之后。窗口出现即带最终标题与几何，不再闪 `(0,0)` 空窗。
- `SnapAssistWindow` 懒加载：`start()` 不再加载第二个 QML 根；新增 `ensureSnapAssistWindow()` 在首次 `showSnapAssist()` 时加载并建立定时器与 `activeChanged` 连接。
- WebView2 环境懒初始化：新增 `ensureWebView2Env()`；移除 `start()` 中的 `CreateCoreWebView2EnvironmentWithOptions` 调用；在 `ensureEngine()`、`runDiagnostics()`、`clearBrowsingData()`、打开 settings/diagnostics 内部页时按需创建。纯新标签页启动不再拉起 `msedgewebview2.exe`；`webView2Version` 在环境 ready 后补齐。
- `m_window` 按 `objectName == "browserWindow"` 查找（不再假设 `rootObjects().constFirst()`）。
- 期间临时探针 QML/日志已全部移除。

### 27.3 验证

- 单测：`BreezerTests -platform offscreen` → **51 passed, 0 failed**。
- 懒加载 WebView2：本地 HTTP 页面 `--eval-file` 探针输出 `navigation.success=true`、`title=LazyEnvOK`、`text=ok`。
- 懒加载 SnapAssist：见 §26.2 复验。
- 桌面快捷方式启动（清空 standby 后采样窗口矩形与屏幕像素）：窗口出现时即带 `新标签页 — Breezer` 与保存的 `(284,132,1870,1163)`（此前先出现 `(0,0,1920,1230)` 空白 `Breezer`）；安静条件下窗口约 1.0–1.5s 出现、首帧约 1.7–2.2s 可见。注意本机 Tender 待机层会遮挡屏幕采样；测量前需先唤醒，且系统负载会让绝对毫秒有较大抖动（用 `PrintWindow` 可绕过遮挡取证）。
- `dist/Breezer.exe` 已更新：SHA256 `ae364a873b0252a84db961c9bfdecf9b0a0834a72659c7ac1f12cc3e704b5912`（与 `build/release/Release/Breezer.exe` 一致）。

---

## 28. 2026-12-27：内部页返回历史 + 常用站点高清 favicon

### 28.1 内部页跳转后无法返回（bug）

- 现象：从网页跳转到内部页（菜单 → 下载 / Ctrl+J / Ctrl+H / 新标签页入口 / 设置→路由 / 错误页→路由）后，工具栏后退置灰，无法回到原页面或上一张内部页。
- 根因：`Tab` 只有单个 `internal` 字段，`openInternal()` 直接覆写它并把 `canGoBack/canGoForward` 置 false；WebView2 引擎其实一直停在原网页（只是被隐藏），但没有任何结构记录「进入内部页之前在哪」。
- 修法（`src/shell/ShellController.{h,cpp}`）：
  - `Tab` 新增虚拟历史 `history`（`HistoryEntry{internal,url,title}`）+ `historyIndex`。`internal` 为空表示 WebView2 页快照；WebView2 自己管理网页之间的前进/后退，虚拟历史只记录涉及内部页的转换。
  - `openInternal()`：当前页先同步进历史，截断前进项，再追加目标内部页（同页重复调用不新增项）。`goBack()/goForward()` 在内部页上走虚拟历史，回到 Web 快照时仅 `internal.clear()` + 恢复 url/title + 重新显示引擎（不重新导航）；在网页上仍走 `engine->back()/forward()`。网页导航（`urlChanged`）更新当前 Web 快照并丢弃前进项；`canGoBack/canGoForward` 按当前状态返回内部栈或引擎状态。
  - 内部页点链接/输入网址走 `openUrl()` 时虚拟历史重置为单个 Web 项（与旧行为一致，不保留内部页返回）。
  - `BrowserWindow.qml` 增加 `Alt+Left/Alt+Right` Shortcut：网页聚焦时由 WebView2 accelerator handler 处理，内部 QML 页无 WebView2 焦点也能后退/前进。
- 用户方案取舍：不做「内部页一律开新标签」——内部页之间也有导航（新标签页→设置/历史/下载、设置→路由、InternalNav chips），全部新开标签会污染标签栏且内部页之间仍无返回；支持返回是浏览器常规语义，且原始 WebView2 页面零成本保留。

### 28.2 首页「常用站点」图标发糊

- 根因：`WebView2 ICoreWebView2_15::GetFavicon(PNG)` 只返回 16×16（实测用户 `browser.db` 15 条 favicon 全为 16×16）；新标签页 tile 图标逻辑 28px，150% DPI 需 42 物理像素，16px 源被放大 ~2.6× → 糊。参照 Tender 高清图标口径（高清源 + DPR `sourceSize` + 旧低清缓存升级）。
- 新增 `src/core/FaviconFetcher.{h,cpp}`：
  - `faviconCandidatesScript()`：在页面里收集 `apple-touch-icon` / `rel=icon` / `msapplication-TileImage`（resolve 成绝对 http(s) URL，跳过 SVG），返回 `{url,size,type,kind}`。
  - `faviconCandidateUrlsFromHtml()`：扫描首页 HTML 的 `<link>`/`<meta>`（后台升级已存低清图标用）；`faviconCandidateUrls()`：按声明尺寸降序 + 根路径回退（`/apple-touch-icon.png`、`/apple-touch-icon-precomposed.png`、`/favicon.ico`）。
  - `decodeFaviconImage()`：PNG/JPEG/ICO；多帧 ICO 手选最大帧（PNG 帧直接解，DIB 帧重包单帧 ICO）。`encodeFaviconDataUri()`：缩至 ≤128px、PNG data URI ≤60KiB（`browser.db` 上限 64KiB）。`faviconPixelDimension()/faviconIsLowRes()`：读 PNG/ICO 尺寸。
  - `FaviconFetcher`：QNetworkAccessManager + 活动代理（`ProxySettings::proxyForUrl`）+ 6s/8s 超时，串行队列；声明候选命中 ≥64px 提前结束。
- `ShellController`：`faviconChanged` 不再让 16×16 覆盖已有高清图标，并触发 `requestHighResFavicon()`（页内 DOM 候选一次/主机/会话）；启动 1.2s 后 `upgradeTopSiteFavicons()` 对 topSites 域名（≤7）扫描首页 HTML 升级旧 16px 库存；`topSites()` 在同一域名及子域名的 favicon 中选像素尺寸最大者；清浏览数据时取消并清节流集合。
- `qml/FaviconBadge.qml`：按 `Screen.devicePixelRatio` 计算 `sourceSize`（`Math.ceil(size * Math.max(2, dpr))`）+ `mipmap: true`，高清源下采样不放大。

### 28.3 验证

- 单测：`BreezerTests -platform offscreen` → **52 passed, 0 failed**（新增 `faviconHighResHelpers`：候选排序/SVG 跳过/HTML 解析/缩码/尺寸/多帧 ICO/本地 HTTP 拉取）。
- 内部页返回真机脚本（scratch `verify.py`，物理点击工具栏按钮 + 快捷键）：25/25 PASS — 网页→下载→后退点击回网页；前进回下载；网页→下载→历史→后退×2→前进×2；Alt+Left 内部页生效；WebView2 网页历史跨内部页保留（B→下载→后退 B→后退 A）；新标签→下载→后退回新标签；重复 Ctrl+J 不产生重复历史项。
- favicon 真机脚本（`verify_favicon.py`）：6/6 PASS — 访问声明 128px apple-touch-icon 的本地页，`browser.db` 中从 WebView2 16px 升级为 128px；预置 16px 库存 + 新标签页启动，后台升级到 128px。
- 真实配置副本升级（`%APPDATA%/Breezer` 复制到 scratch，仅改 scratch）：`bilibili.com` 128、`zhihu.com` 128、`deepseek.com` 128、`github.com` 120、`gitee.com` 64；子域名旧 16px 保留但 `topSites()` 选同域最大图标。
- `dist/Breezer.exe` 已更新：SHA256 `56b339aceaf6dc2e9e398eb831a5afa16e040c821b86ea5acd5823542995f4a9`（与 `build/release/Release/Breezer.exe` 一致）。

---

## 29. 2026-12-27：切换窗口回来后网页失焦（Space 不响应）

### 29.1 现象与根因

- 现象：Breezer 正在播放 B 站视频，Alt-Tab/点其他窗口后再回来，直接按 Space 不暂停/继续，必须先点一下页面；最小化后还原同样。
- 根因：切回时 Win32 激活的是顶层 Qt 窗口 HWND，`GetGUIThreadInfo.hwndFocus` 不在 `msedgewebview2.exe` 的 `Chrome_WidgetWin_1` 上，WebView2 controller 没收到重新 `MoveFocus`，页面收不到键盘事件（与全屏切换失焦同源，但这次触发点是普通窗口激活）。
- 坑：无 chrome 控件聚焦时 `QQuickWindow::activeFocusItem()` 并不为 null，而是返回窗口的 `QQuickRootItem`（`contentItem`）；若用它做「是否有 QML 焦点」的判据会永远跳过重聚焦（实测初版修法因此无效）。只有 omnibox/搜索框等真正聚焦时才是 `QQuickTextInput` 等其他 item。

### 29.2 改动

- `ShellController` `QWindow::activeChanged`：窗口变为 active 且 `!chromeOwnsFocus()` 时，`QTimer::singleShot(0)` + `singleShot(60)` 调用 `refocusActiveContentOnActivate()` → `refocusActiveContent()` → 当前网页 tab `engine->focus()`（`MoveFocus(PROGRAMMATIC)`）。
- `chromeOwnsFocus()`：`activeFocusItem()` 非空且不等于 `contentItem()` 才视为 QML chrome 持有焦点（omnibox、查找条、对话框输入等），此时不抢焦点；内部页（`t->internal` 非空）仍由 `refocusActiveContent()` 跳过。
- 全屏路径 `setFullScreenInternal()` 原有 0ms/60ms refocus 保持不变。

### 29.3 验证

- 单测：`BreezerTests -platform offscreen` → **52 passed, 0 failed**。
- 本地测试页 e2e（scratch 探针，页面 `keydown` 计数回传本地 HTTP server；真实鼠标点击 + `keybd_event` Space；另一个 Tk 窗口模拟 Alt-Tab）：
  - 旧 `dist/Breezer.exe`：A 点击后 Space=1、B 切窗回来不点击 Space=0、C 最小化还原 Space=0（复现 bug）。
  - 新 `build/release/Release/Breezer.exe` / 重新打包后的 `dist/Breezer.exe`：A=1、B=1、C=1、D（Ctrl+L 聚焦 omnibox 后切窗回来按 Space）页面=0（不抢 omnibox 焦点）。
- 打包后 `dist/Breezer.exe` 与 `build/release/Release/Breezer.exe` SHA256 一致：`E3A0842A3080610222675ED624BDFBF8396F516C798E0F1F25E65894A3C5158`。

---

## 30. 2026-12-27：首页常用站点与标签 favicon 加圆角（C++ 预烘焙圆角）

### 30.1 需求与最终实现

- 用户要求：给 Breezer 首页图标和标签图标加圆角；并反馈初版圆角后 favicon「又糊成一批了」。
- 最终实现（C++ 侧把圆角烘焙进存储的 favicon data URI，QML 恢复纯 `Image` 高清解码管线）：
  - `src/core/FaviconFetcher.{h,cpp}`：`roundFaviconCorners(QImage)`（`QPainter` 抗锯齿裁剪，圆角半径 = `0.25 * min(w,h)`，保持尺寸/宽高比）；`roundFaviconDataUri(QString)`（解析 base64 data URI → 解码 → 四角已有透明则原样返回 → 否则圆角后以 ≤63 KiB PNG data URI 重编码）。
  - 应用点：`FaviconFetcher::finishJob` 在编码前 `roundFaviconCorners`；`ShellController` 启动加载 `m_store->favicons(500)` 时对存量逐个 `roundFaviconDataUri` 并把旧方形缓存写回 DB（迁移）；WebView2 `faviconChanged` 的 16px data URI 先圆角再存/显示。
  - `qml/FaviconBadge.qml`：恢复为纯 `Image`（`sourceSize = ceil(size * max(2, dpr))` + `mipmap: true` + `PreserveAspectFit`），不再使用 Canvas/MultiEffect；仅字母块 fallback 的 `cornerRadius = max(2, round(size*0.25))`（16→4、20→5、28→7）。
- 两个被否掉的 QML 方案（**勿重试**）：
  - `layer.enabled + layer.effect: MultiEffect { maskEnabled; maskSource: Rect }`：Qt 6.8.3 / 150% DPI 下 16 logical 图标只切出约 2px 硬边倒角（mask 被阈值化成 0/255、半径缩放失真），且多一层 shader 依赖。
  - `Canvas` 裁切 + `ctx.drawImage(Image item, dx, dy, dw, dh)`：实测 QML Canvas 对 Image item **忽略目标缩放**，按 `sourceSize` 纹理尺寸以逻辑单位绘制（只画出左上角局部，图案被放大且糊）；且 `canvasSize` 默认是逻辑像素（28→28，被 1.5× 放大成 42 物理）进一步发糊。这就是「又糊成一批了」的根因。

### 30.2 验证（150% DPI）

- 单测：`BreezerTests -platform offscreen` → **52 passed, 0 failed**。
- 真机隔离实例（scratch `cfg`，本地 HTTP 页声明 16px/128px 详细图标：洋红底 + 白环 + 黑十字；tab0=网页、tab1 激活 `breezer://newtab`；`PrintWindow(hwnd, hdc, PW_RENDERFULLCONTENT=2)` 抓窗口自身 QML 内容）：
  - 首次抓取存储：`favicons` 行 128×128 PNG，四角 alpha `[0,0,0,0]`、四边中点 alpha 255、角部抗锯齿像素 59；模拟旧方形缓存覆写后再启动，DB 行被迁移为圆角 URI（四角 alpha 0）。
  - 标签图标：24×24 物理（16 logical），四角覆盖 0.00、首行覆盖率 `[0,0.03,0.15,0.47,0.79,0.96,1.0...]`、边缘中点洋红、中心黑十字混合、锐度最大通道跳变 167。
  - 首页磁贴图标：42×42 物理（28 logical），四角覆盖 0.00、首行覆盖率 `[0,0,0,0,0.02,0.07,0.24,0.51,0.78,0.93,0.98,1.0]`、最大跳变 161。
  - 结论 RESULT PASS；QML 运行无报错。

---

## 31. 2026-12-27：首个 WebView2 页面加载期间漏出桌面 → 兜底页 + 预初始化

### 31.1 根因与用户想法评估

- 现象：Breezer 打开后跳转到的第一个网页 WebView2 加载慢，期间只显示顶栏，窗口内容区把桌面漏出来。
- 根因：`WindowShell` 透明窗口 + `BrowserWindow` 内容区无 WebView2 时本来透明；`openUrl()` 立即 `t->internal.clear()` 让 QML 内部页 Loader 卸载；而 §27 把 WebView2 环境/控制器改成懒初始化（首个网页才创建），`CreateCoreWebView2EnvironmentWithOptions` 本身很快且**不启动 msedgewebview2 进程**，真正耗时且必须的是 `CreateCoreWebView2Controller`（拉起浏览器进程，约 0.5s 起步）+ 导航；在此之前内容区既无 QML 页面也无 WebView2 窗口 → 桌面漏出。
- 用户想法评估：**正确**（「未初始化前做 webview 兜底 + 跳转前提前初始化」），补两点细化：
  1. 兜底必须是 QML 不透明覆盖层，而且引擎在首个 `NavigationCompleted` 前要保持 `put_IsVisible(false)`，否则 WebView2 子 HWND 一旦可见会盖住 QML 兜底（出现白屏而不是兜底）。
  2. 「提前初始化」不能同步阻塞在 show 前（会拖慢冷启动），应首帧呈现后异步预热控制器；并让 `DefaultBackgroundColor` 与兜底底色一致，消除揭幕瞬间白帧。

### 31.2 实现

- `ShellController`：
  - `Tab::webContentShown`（首个 NavigationCompleted 前 false）；`Q_PROPERTY(bool contentPending = 当前 tab internal 为空 && !webContentShown)`（NOTIFY `activePageChanged`）。
  - `updateVisibility()`：`show = active && internal.isEmpty() && webContentShown`（首次加载期间控制器保持隐藏，仍可在隐藏态加载并收到 NavigationCompleted）。
  - `navigationCompleted`：首次完成时置 `webContentShown=true` → `updateVisibility()` + `emit activePageChanged()`（显示引擎、撤兜底）。
  - `BrowserEngine::failed`：当前 tab 进入错误页（`internal="error"`，标题「页面加载失败」，detail=message），避免初始化失败时兜底永远转圈。
  - 预热：`afterFrameEnd`（渲染线程）→ `QTimer::singleShot(0, this, ...)` 回 GUI 线程 → 120ms 后 `warmUpActiveEngine()`：对当前无 engine 的 tab `ensureEngine` 预建隐藏控制器/浏览器进程（若当前是 web 初始页则已有 engine，无操作）。另暴露 `Q_INVOKABLE warmUpActiveEngine()`，由 QML 在 omnibox 聚焦、新标签页搜索框聚焦、常用站点 tile hover 时调用。
  - `BrowserEngine::setBackgroundColor` + `WebView2Engine` 实现（`ICoreWebView2Controller2::put_DefaultBackgroundColor`）；`applyEngineBackgroundColor()` 按主题写 `Expressive.surface`（暗 `#141218` / 亮 `#FEF7FF`），在 engine 创建、`setThemeMode`、系统配色变化时调用。
- `qml/BrowserWindow.qml`：`webLoadingFallback`（contentArea 内、内页 Loader 之后）：`visible: internalPage === "" && contentPending`，底色 `Expressive.surface`，居中三颗脉冲圆点（`Expressive.primary`，Timer 260ms 轮换相位，reduced motion 静态）+ 页面标题 + URL；不再用 Canvas 画圆弧（Canvas 在高 DPI 下有分辨率问题）。
- `qml/NewTabPage.qml`：新标签搜索框聚焦、常用站点 tile `HoverHandler.hovered` → `browser.warmUpActiveEngine()`。
- 取舍：纯新标签页启动在首帧后约 120ms 会拉起一个 msedgewebview2 进程（§27 的「纯新标签页不启动 msedgewebview2」不再成立）；换来首个网页跳转不再等待浏览器进程启动。启动到首帧的时间不受影响。

### 31.3 验证（150% DPI，本地 3s 慢页面，PrintWindow 采样）

- 单测：`BreezerTests -platform offscreen` → **52 passed, 0 failed**；QML 运行日志无报错。
- Case A（冷启动 `--open-url http://127.0.0.1:8895/slow`）：内容区底色在 0.33–3.27s 全程为兜底 `(254,247,255)`（有圆点/标题/URL，nonbg≈205），3.50s 直接切到页面绿色 `(46,139,87)`；**无白色帧**。
- Case B（新标签页启动 → 3s 后第二实例 `--open-url .../slow` 走单实例转发，即「打开 Breezer 后第一个跳转」）：
  - 转发前即已存在 6 个带 `--webview-exe-name=Breezer.exe --user-data-dir=...cfgB\WebView2` 的 msedgewebview2 进程（预热生效）。
  - 兜底持续到 3.06s（nonbg≈205），3.31s 切页面绿色；**无白色帧**（DefaultBackgroundColor 兜底生效）。
- 两例 RESULT PASS。
- `dist/Breezer.exe` 已重新打包，SHA256 `d54d97b1842d8d0c87e9cadb42d569f5ae2e02a24353da70d075ac202e0d4e7f`（与 `build/release/Release/Breezer.exe` 一致）。

## 32. 2026-12-29：页面加载慢 → 控制器就绪即显示（不再等首个 NavigationCompleted）

- 现象：国内重 JS 站点尤其慢，整页 `load` 完成前只显示兜底 loading；实测本地慢图页（DCL 59ms / load 3.2s）first-paint 3504ms，页面在 t=74ms 被 `put_IsVisible(false)`，隐藏期间 100ms 定时器被节流到 ~1s；同内核 Edge 对照 first-paint 56ms。
- 根因：`updateVisibility()` 要求 `webContentShown`，而该标记原先只在首个 `NavigationCompleted` 置 true。
- 改动：`Tab::webContentShown` → `Tab::engineReady`，在 `BrowserEngine::ready`（WebView2 控制器创建完成）时置 true 并 `updateVisibility()` + `emit activePageChanged()`；`updateVisibility()` / `contentPending()` 改读 `engineReady`；`navigationCompleted` 不再参与显示切换；初始化失败路径不再置该标记。`webLoadingFallback` 保留，仅覆盖控制器尚未就绪的冷启动窗口（底色与 `DefaultBackgroundColor` 一致，无白闪）。
- 验证：`BreezerTests -platform offscreen` → **54 passed, 0 failed**；同一慢图页 Breezer：first-paint **132ms**（load 3051ms 前），visibilityState 全程 visible，100ms tick 保持 ~100ms。

## 33. 2026-12-30：页面已刷出来随后弹「连接被中断」错误页（假失败）

- 现象：访问网站页面已经渲染，过一会又切到错误页（`连接被中断` 错误码 9，或 `无法访问此网站` 错误码 0）。
- 根因：WebView2（Runtime 159）把两类非错误的中止导航上报为 `IsSuccess=false` + `CONNECTION_ABORTED(9)`（而不是 `OPERATION_CANCELED(14)`）：① 被新导航顶替的导航（页面 JS 连续跳转、加载中再点/再输入/reload、连续 location 赋值）；② 变成下载的主框架导航（链接、表单、`location.href` 指向 attachment）。`shouldShowErrorPage()` 只过滤 14，且 `NavigationCompleted` 先于后续的 `NavigationStarting` / `DownloadStarting` 到达（实测顺序：`starting id=3` → `completed id=3 ok=0 status=9` → `starting id=4` 或 `downloadStarting`），于是直接 `setErrorForTab(9)`；错误页把 `internal` 置 `error` 后，后面新导航成功也不会清除它。§32 之后控制器在 ready 时即显示，用户因此先看到页面刷出来，再被错误页盖掉。
- 改动：
  - `src/core/NavigationRules.{h,cpp}`：`isAbortLikeWebError(status)`（0/9）。
  - `src/engine/WebView2Engine.cpp`：记录 `latestNavId/latestNavUrl/navEpoch/navInFlight`；`NavigationCompleted` 对 abort 类失败先挂起 250ms（`holdAbortFailure`），期间收到 `NavigationStarting`（顶替）或 `DownloadStarting`（转下载，按 URI 匹配）即取消；取消/转下载统一上报状态 14（`OPERATION_CANCELED`）。旧导航 ID 的迟到完成事件直接忽略。
  - `BrowserEngine` 新增 `navigationStarted(url)`；`ShellController` 收到后 `++navGeneration`，使前一次导航留下的 status-0 650ms 错误定时器失效。
  - 单测：`isAbortLikeWebError(9/0)=true`、`(14/13)=false`。
- 验证：`BreezerTests -platform offscreen` → **54 passed, 0 failed**；本地探针（`--tabs-probe`）：
  - JS 连续两次跳转（第一次未完成即被第二次顶替）：修复前 `internal=error errorCode=9`，修复后 `internal=""`、停在第二个页面、`navEvents=[1:0 起始页, 1:0 目标页]`。
  - 页面点击下载链接 / `location.href` 指向 attachment：修复前 `errorCode=9`，修复后 `internal=""`、`loading=false`、`navEvents` 末尾 `0:14`，文件照常落盘（x.bin 1024B）。
  - 未回归：302、JS 跳转、外链协议（`weixin://`，0:14）、死端口（错误页 0）、立即 RST（错误页 10）。

## 34. 2027-01-02：选中文字识 URL「跳转到…」+ 地址栏输入失灵 + 点网页空白不收候选栏

- 功能 1：选中文本右键菜单自动识别 URL，新增独立选项「跳转到 <url>」（与「搜索选中内容」分开显示）。
  - `tb::urlFromSelectedText()`（`src/core/NavigationRules.{h,cpp}`）：纯函数，接受 `http(s)://`、`www.`、裸域名、`localhost:port`、IPv4:port；剥掉首尾引号/括号与句末标点；整段不是 URL 时按空白 token 取第一个 URL；拒绝邮箱、`javascript:`/`mailto:`、版本号（`3.14`）。单测 `extractsSelectedTextUrls`。
  - `ShellController`：`contextMenuRequested` 时把 `selectedUrl` 写进 `contextMenuInfo`；新增 `Q_INVOKABLE contextOpenSelectedUrl()`（关菜单后 `openUrl`）。
  - `qml/BrowserWindow.qml` 右键菜单新增 `MenuRow { text: "跳转到 " + selectedUrl; onClicked: browser.contextOpenSelectedUrl() }`。
- 修复 2a：地址栏（omnibox）不响应 Ctrl+A / 鼠标选择 / 粘贴等。
  - 根因 1：WebView2 子 HWND 在另一进程，QML chrome 拿到 activeFocusItem 后 Win32 键盘焦点仍在网页子窗口（点击地址栏或 Ctrl+L 后按键仍进了页面）。`ShellController` 连接 `QQuickWindow::activeFocusItemChanged`：聚焦项非 contentItem（即 chrome/dialog 控件）时 `requestActivate()` + `SetFocus(顶层 HWND)`。
  - 根因 2：QML `TextInput` 默认 `selectByMouse: false`，且未显式处理编辑快捷键。omnibox 加 `selectByMouse: true`，`Keys.onPressed` 显式处理 Ctrl+A/C/X/V（`selectAll/copy/cut/paste`）。
- 修复 2b：点击 WebView2 页面（含空白处）不收起 omnibox 候选栏，只有点上方 chrome 空白才收起。
  - 根因：`add_GotFocus` 只在 WebView2 从「失焦」变「聚焦」时触发；omnibox 抢到 QML 焦点时并没有改变 WebView2 的原生焦点，再点页面不会触发 GotFocus。
  - 修法：注入脚本追加 `pointerdown` capture 监听，`postMessage({type:'pagePointerDown'})`；`WebMessageReceived` 收到后 `emit contentFocused()`（→ `chromeDismissRequested` → `blurChromeInputs`）。`BrowserEngine::contentFocused` 注释同步更新。
- 验证（GUI E2E 由用户中途叫停，只做到本地探针那一步）：
  - 单测：`BreezerTests -platform offscreen` 全绿（见本轮实测输出）；`extractsSelectedTextUrls` 通过。
  - 修复前本地探针：点地址栏后键盘焦点仍在 `Chrome_WidgetWin_1`，键入 ab 进了页面 `<input>`；点页面空白后候选栏窗口仍在。
  - 修复后本地探针（build exe，隔离 config）：点地址栏后 `GetGUIThreadInfo.hwndFocus` = Qt 顶层窗口；SendInput 键入 `hello` → 地址栏内容 `hello`；Ctrl+A 后输入 `Z` → `Z`；Ctrl+V → `pasted text`；鼠标拖选 → 剪贴板 `d text`；点网页空白后候选栏窗口消失。
  - 右键「跳转到 …」菜单行未做 GUI 实测（用户要求停 E2E），由纯函数单测 + WebView2 `selectedText` 到 `selectedUrl` 的既有菜单链路确认；后续可补一次右键选中 URL 的截图。
  - `dist/Breezer.exe` 已重打包（`tools/package.ps1`，windeployqt 完成），SHA256 `c27b8c9c0fb9ee2381b07317f580c39210fe8d5e40e6246057a30e4d7358b76a`，与 `build/release/Release/Breezer.exe` 一致。

## 35. 2027-01-02：Breezer 运行中从资源管理器打开 HTML / PDF 会替换当前标签页

- 现象：Breezer 已打开且停在某页面时，双击 `.html`（或 `.pdf`）经文件关联启动第二个进程，已打开窗口的当前标签页被该文件替换；预期是新增标签页并切换到新标签（保留原页面）。
- 根因：`Breezer.html` 与 `Breezer.pdf` 的 ProgID 命令共用 `DefaultBrowser::htmlCommand()` → `"<exe>" --open "%1"`；第二实例把 `--open` 转成 `open-path:` 发给已有实例，`ShellController::handleSecondInstance()` 的 `OpenPath` 分支调用 `openLocalPath()`，而 `openLocalPath()` 走 `openUrl()` 直接导航当前活动标签页。
- 修复：`ShellController::openLocalPath()` 改为 `newTab(url)`（新增标签并激活；同时覆盖 Ctrl+O 打开本地文件）；`handleSecondInstance()` 在 `OpenPath`（文件存在）与 `NewTab` 后置 `openUrlSeen = true`，避免同一请求带 `--settings` 时再覆盖刚打开的文件标签。HTML 与 PDF 走同一路径，一并修复。
- 验证：
  - 单测：`BreezerTests -platform offscreen` → **55 passed, 0 failed**。
  - GUI 实测（build exe，隔离 `--config-dir` 临时目录 + 本地 HTTP 源站）：首实例打开 `original.html` 后，第二实例 `--open doc.html` → 窗口标题变为 `doc-page — Breezer`，`session.json` 两个标签 `[original.html, .../doc.html]`、`active=1`；再 `--open sample.pdf` → 标题 `sample.pdf — Breezer`，三个标签、`active=2`；再 `--open "sp ace.html"` → 标题 `space-page — Breezer`，四个标签、`active=3`（原标签始终保留）。
  - `dist/Breezer.exe` 已重打包（重命名运行中的旧 exe 后 `tools/package.ps1`，windeployqt 完成），SHA256 `d30a1a07b69b22cfa99408bf64884eeb448cadf476bd96b4e9751db4b72410ee`，与 `build/release/Release/Breezer.exe` 一致；dist exe 隔离配置复测 `--open original.html` → `--open doc.html` 得两标签、`active=1`。已强杀旧进程并重新拉起，`session.json`（`clean=false`）自动恢复原 4 个标签。
