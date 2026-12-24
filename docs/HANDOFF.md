# TenderBrowser HANDOFF（M0-a / M0-b 完成）

- 日期：2026-12-24
- 状态：M0-a、M0-b 探针已跑通并留存结果；G1–G5 全部通过（限制项见下）；**M1（简化版，按用户 2026-12-24 裁决范围）已落地并验证**（见 §6）；M2–M6 未开始。
- 结果归档：`docs/shots/m0-*.json`、`docs/shots/m0-04-grab-150pct.png`、`docs/shots/m1-*.png`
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
- M2：标签系统（多 controller、后台 suspend、拖拽、会话恢复）、新窗口/弹窗策略、查找/缩放/DevTools/右键菜单/权限/外部协议/错误页、`ContainsFullScreenElementChanged` 窗口全屏、`ProcessFailed`。
- M3：RouteRules/RouteHandler/LocalStaticServer/ProxyConfig 正式化；SW 兜底（CDP Fetch）决策；本地 HTML 静态服务（随机端口+token）。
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

