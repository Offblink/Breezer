# Breezer SPEC

- 日期：2026-12-24
- 状态：设计定稿 v0.1；**M0–M6 全部里程碑已落地并验证**（M0-a/M0-b 2026-12-24 G1–G5 通过；M1–M5 见 `docs/HANDOFF.md` §6–§10；M6 默认浏览器/单实例/图标/安装脚本 + M5 余项见 §11）
- 项目名 / 可执行文件：`Breezer` / `Breezer.exe`
- 仓库落点：`C:\Users\37549\Desktop\Vibe Coding\useful\Breezer\`
- QML 模块：`Breezer`；单实例键：`Breezer.SingleInstance`
- 配置目录：`%APPDATA%\Breezer\`（环境变量 `BREEZER_CONFIG_DIR` 可覆盖）
- 技术栈：C++20 + Qt 6.8.3（Core / Gui / Qml / Quick / Sql / Network）+ Win32 + WebView2（Evergreen Runtime + WebView2 SDK）+ CMake + MSVC 2022 Build Tools
- 平台：Windows 11 x64（本机 10.0.26300）
- 设计系统唯一来源：复制 Tender 的 `qml/Expressive.qml` 与小组件；视觉细则见 `docs/UIUX.md`
- 关系：**独立项目**；Tender 本体零改动；不嵌入 Tender，不共享进程/运行时

---

## 1. 一句话目标

一个独立的 Windows 11 浏览器：作为系统默认浏览器接管 `http/https`；页面用 WebView2；外壳与设置页复刻 Tender 的 M3 Expressive 视觉与交互；内置 WebView2 引擎级路由（可把站点/请求替换为本地静态页或屏蔽）、Flower 语义的分段续传下载器、Tender 风格的标签条 / 工具栏 / 内部页。不要求 Google 账号登录与 Chrome 商店扩展。

## 2. 设计纪律（不可协商）

1. **独立**：独立仓库、独立 exe；不改 Tender 源码、不给 Tender 加依赖、不注册 Tender 的钩子。Tender 的 `Expressive.qml` 与选定组件以**复制 + 哈希校验**复用（`tools/sync-tender-ui.ps1`），不跨仓引用。
2. **引擎唯一**：v1 页面引擎只用 WebView2；所有引擎调用收在 `BrowserEngine` 接口后；QML 不得 import/依赖 WebView2 类型。CEF 仅作为未来替换项，不预埋双栈实现。
3. **airspace 铁律**：
   - 能进入布局的 chrome（书签栏、查找条、下载提示条）→ 改变 WebView2 的 `Bounds` 来让位，**不叠 QML**。
   - 必须浮在网页上的东西（omnibox 下拉、右键菜单、标签悬停预览、权限框）→ **独立无边框 tool 窗口**。
   - 内部 QML 页（设置 / 历史 / 书签 / 下载 / 路由 / 诊断 / 新标签页）→ 隐藏内容 HWND 后整页显示 QML。
   - 禁止 QML 半透明层盖在 WebView2 上；禁止在内容区做交叉淡入叠层。
4. **不侵入系统**：不装全局键盘/鼠标钩子；不注入其他进程；不写 HKLM；不需要管理员；只写 HKCU 与 `%APPDATA%\Breezer`（以及用户选择的下载目录/本地路由目录）。
5. **失败显式**：代理不可达不静默直连；下载未完成不得出现真名；路由文件不得逃出白名单根目录；URL 参数严格转义；未知协议先确认。
6. **本地优先**：无遥测、无云同步、无推荐流；不引入远程搜索建议（v1）。
7. **UI 纪律**：页面/组件不得写死颜色与圆角，一律取 `Expressive.*` 与 `App.*`（`App.accentColor` / `App.onAccentColor` / `App.reducedMotion` / `App.darkTheme`）；具体数值与状态见 `docs/UIUX.md`。

## 3. 范围

### 3.1 In scope

| 模块 | 内容 | 里程碑 |
|---|---|---|
| 引擎 | WebView2 宿主、环境/每标签 controller、bounds/DPI/圆角、suspend、生命周期清理、崩溃恢复 | M0-a / M1 |
| 窗口壳 | 无边框 Tender 风格窗口、8 向 resize、拖动、最大化/贴靠 120ms 可中断几何动画、圆角切换 | M1 |
| 标签 | 新建/关闭/重开/切换、拖拽重排、中键关闭、滚轮切换、溢出滚动、拖出成新窗口、会话恢复、后台 suspend | M2 |
| 导航 | 后退/前进/刷新/停止/主页、omnibox（URL/搜索/本地路径）、历史建议、错误页 | M1/M2 |
| 浏览器功能 | 页内查找、缩放（按站点持久化）、HTML5 全屏、F11、DevTools、查看源代码、打印、内置 PDF、右键菜单、权限弹窗、外部协议、新窗口/弹窗策略 | M2 |
| 数据 | 历史、书签、下载记录、按站点缩放、权限决策、session、清浏览数据 | M5 |
| 路由与代理 | `WebResourceRequested` 规则路由（block / localPage / localSite / redirect）、命中日志、本地静态服务（打开本地 HTML）、出口代理（系统/直连/自定义） | M3 |
| 下载 | Flower 语义分段续传引擎 + WebView2 原生回退混合；下载页；暂停/继续/取消；`.part` 条子与锁 | M4 |
| 默认浏览器 | `http/https` 能力注册、设为默认流程、`--open-url`、单实例转发；`.html/.htm` 可选 | M6 |
| 兼容性 | `breezer://diagnostics` 自检页、`--compat-probe`、真站矩阵、“用 Edge 打开”回退 | M2/M5 |
| 系统集成 | Tender 任务栏/切换器自动识别（普通顶层窗口）、AUMID/图标、铜雀可锁本 exe、打包与安装脚本 | M6 |

### 3.2 明确不做（non-goals）

- Google 账号登录（含 `accounts.google.com` 流程）；Chrome Web Store 扩展与 MV3 扩展生态（v1 不启用 `AreBrowserExtensionsEnabled`）。
- 自研密码管理器、账号同步、书签/历史云同步、PWA 安装、扩展管理页。
- 跨平台（仅 Windows 11 x64）。
- 让其他应用借浏览器上网的**系统级代理服务器**（Block 的 8888/CONNECT 方案不迁移；本地路由只服务本浏览器）。
- IE 模式与 ActiveX / U 盾站点（提供“用 Edge 打开”）。
- DRM（Widevine/PlayReady）兼容性承诺（实测为准，失败回退 Edge）。
- PDF 的静默默认接管（Windows 11 UCPD 保护；v1 注册 `Breezer.pdf` 处理程序，默认程序由用户在系统设置确认）、邮件 / 图片等其他默认文件关联（除可选的 `.html/.htm`）。
- 标签固定（pinned tabs）、标签分组、垂直标签栏、分屏、侧边栏、阅读列表、翻译、AI 侧栏。
- 在 Tender 内嵌浏览器（不走 `PageWindow` / QML 内联 WebView）。

### 3.3 v1 验收总纲

1. 设为默认浏览器后，Win+R / 资源管理器 / 第三方应用的 `http(s)` 链接都在本浏览器打开；第二实例转发到已有进程新标签。
2. B 站视频可播放（含 1080p 档、全屏、弹幕）；诊断页显示 H.264/AAC + MSE 通过。
3. 路由规则能把指定主机映射到本地静态站（含 CSS/JS/WASM/MP4 Range），能把关键字命中的站点换成 Tender 风格屏蔽页；规则关闭时对普通网页零影响。
4. 下载 100MB+ 文件：多流、暂停续传、杀进程后重启续传、完成前只有 `.part`、完成后 sha256 一致；代理不可达明确失败。
5. 无 WebView2 残留进程、无半截真名文件、无系统代理/端口副作用。

## 4. 引擎决策与已验证事实

### 4.1 原型定位与失败根因

原型：`C:\Users\37549\Desktop\Vibe Coding\稀土\HViewer.pyw`（"HTML5浏览器 v3.0"，PyQt5 + PyQtWebEngine 5.15.7 / Qt 5.15.2）。

本机实测（同引擎能力探针）：

```json
{"ua":"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) QtWebEngine/5.15.2 Chrome/83.0.4103.122 Safari/537.36",
 "canMp4Avc":"", "canMp4AvcOnly":"", "canMp4Aac":"",
 "hasMS":true, "msAvc":false, "msAac":false, "msVp9":true, "msAv1":true}
```

结论：B 站“不支持 HTML5 播放器”是 **Qt WebEngine 无 H.264/AAC 专有编解码 + Chromium 83 过旧**；原型把 UA 伪造成 `Chrome/120` 也不能通过编解码探测。原型代码不迁移；其功能清单映射见 §6 / §11。

### 4.2 引擎定案：WebView2

本机已安装 WebView2 Runtime：`159.0.4402.78`（`C:\Program Files (x86)\Microsoft\EdgeWebView\Application`）。Edge Chromium 同源，自带 H.264/AAC/MP4、VP9/Opus、AV1 与 MSE；运行时随系统 Evergreen 更新，不随安装包增大。

使用到的 WebView2 能力（M0 逐项确认 API 可用）：

- 环境/控制器：`CoreWebView2Environment`、`CreateCoreWebView2ControllerAsync`、`CoreWebView2Settings`、`Controller.Bounds` / `RasterizationScale` / `IsVisible`、`TrySuspendAsync` / `Resume`。
- 事件：`NavigationStarting`、`SourceChanged`、`DocumentTitleChanged`、`HistoryChanged`、`NavigationCompleted`、`NewWindowRequested`、`DownloadStarting`、`PermissionRequested`、`ContextMenuRequested`、`ContainsFullScreenElementChanged`、`ProcessFailed`、`WebResourceRequested`、`FaviconChanged` / `GetFaviconAsync`（或自行抓 `/favicon.ico`）、`AcceleratorKeyPressed`。
- 能力：`CookieManager.GetCookiesAsync`、`ExecuteScriptAsync`、`CallDevToolsProtocolMethod`、`OpenDevToolsWindow`、`ShowPrintUI`、`Find` API（不可用则 CDP/`window.find` 兜底）、`AdditionalBrowserArguments`（`--proxy-server`）。
- 清理：控制器 `Close()`、环境释放、退出后断言 `msedgewebview2.exe` 无残留。

### 4.3 M0 决策门（未过不得进入 M1 之后）

| 门 | 测试 | 通过判据 | 未过怎么办 |
|---|---|---|---|
| G1 B 站播放 | 打开 B 站播放视频，切 1080p，全屏，弹幕 | 视频有声有画、全屏切换正常、弹幕动；`--compat-probe` 中 `msAvc/msAac=true` | 停线重评：改 CEF（须 `ffmpeg_branding=Chrome` / 专有编解码），更新本 SPEC |
| G2 路由拦截 | `WebResourceRequested` 替换主文档 + 子资源 + 本地 MP4 Range | 主文档可替换；Range 206 可播；`..` 403；普通站点零影响 | Service Worker 绕过则补 CDP `Fetch` 兜底并列限制 |
| G3 下载拦截 | `DownloadStarting` 取消并交自研引擎；cookie 取用；原生回退 | 自研下载带登录态成功；blob/POST 回退原生成功 | 回退路径留原生；自研引擎只对可重放 GET |
| G4 代理 | `--proxy-server` 生效；不可达时的表现 | 自定义代理流量走代理；失败不回落直连 | 改系统代理/重建环境策略并文档化 |
| G5 DPI/圆角 | 150% 缩放下 bounds、DWM 圆角、阴影 | 内容区物理像素对齐，无错位/白边 | 调整 `RasterizationScale`/DWM 属性后复测 |

**M0 实测结论（2026-12-24，详证 `docs/HANDOFF.md` + `docs/shots/m0-*`）**

- G1：B 站播放（MSE blob、有声有画、时间推进）、弹幕、`document.fullscreenElement` 进入全屏通过；`msAvc/msAac/msAvcHigh=true`；1080p 选项需 B 站登录（未登录 360P）→ 登录属站点策略。全屏需真实用户手势（CDP 前需一次真实点击）；窗口级全屏扩展留 M2（`ContainsFullScreenElementChanged`）。
- G2：主文档/子资源/Range 206/416/`..` 403/普通 host 零影响通过；**Service Worker 脚本请求绕过 `WebResourceRequested`**（注册失败、routeLog 无请求）→ M3 需 CDP `Fetch` 兜底或明示限制。
- G3：自定义 GET 取消原生后带 CookieManager 的 HttpOnly Cookie 下载成功（sha256 一致、无 `.part` 残留）；blob 走原生回退（`ResultFilePath` 须 Windows 反斜杠路径）；`--download-probe` 无窗骨架退出码 0/1/2 符合约定。
- G4：`--proxy-server` 生效（代理日志可见请求）、不可达报 `webErrorStatus=9` ERR_PROXY_CONNECTION_FAILED 不回落直连；`--no-proxy-server` 正常。观察：WebView2 自身会经代理连接 `config.edge.skype.com`/`nav-edge.smartscreen.microsoft.com`。
- G5：150% 下内容逻辑 `[0,96,1280,724]` = 物理 `[0,144,1920,1086]`，页面 `innerWidth/Height=1280/724`、`dpr=1.5`；截图圆角 28（物理 42）无白边。**架构修正**：Qt Quick 合成面盖在 WebView2 子 HWND 上 → QML 只画 chrome、内容区保持透明；底部圆角用顶窗 `SetWindowRgn` 裁切。
- 实现注记：WebView2 `ICoreWebView2EnvironmentOptions` 用 SDK 类并保活（自写最小实现导致环境创建永不回调）；SDK 头 include 前需 `#undef __has_attribute`；`--compat-probe` 与 `--route-probe`/`--download-*` 探针 CLI 已实现。

## 5. 架构

### 5.1 进程模型

单进程（`Breezer.exe`），单实例（`QLocalServer`）；无后台常驻服务、无托盘常驻（关最后一个窗口即退出）。所有 WebView2 标签共享一个 `CoreWebView2Environment` 与用户数据目录；每标签一个 controller，由宿主子窗口托管。

```
Breezer.exe (C++20 + Qt6 QML)
├─ ShellController            窗口几何/动画、单实例、CLI 探针、DPI
├─ TabManager / Tab           标签生命周期、suspend、session、新窗口请求
├─ BrowserEngine (接口)       导航/缩放/查找/全屏/权限/下载事件
│   └─ WebView2Engine         环境/controller/事件桥
├─ RouteEngine                RouteRules / RouteHandler / LocalStaticServer / ProxyConfig
├─ DownloadManager            Probe / Landing / AdaptivePool / CookieBridge
├─ BrowserStore (SQLite)      history / bookmarks / downloads / zoom / permissions
├─ OmniboxService             URL 识别、历史/书签/标签建议
├─ DefaultBrowser             能力注册、默认判定、assoc-probe
├─ Settings (QSettings INI)   config.ini
└─ QML (Breezer 模块)   BrowserWindow.qml / 独立浮层窗 / 内部 QML 页
```

### 5.2 目录结构

```
Breezer/
  CMakeLists.txt  CMakePresets.json
  src/main.cpp
  src/shell/ShellController.{h,cpp}
  src/engine/BrowserEngine.h
  src/engine/WebView2Engine.{h,cpp}
  src/engine/WebView2Events.{h,cpp}
  src/core/TabManager.{h,cpp}
  src/core/BrowserStore.{h,cpp}
  src/core/OmniboxService.{h,cpp}
  src/core/Settings.{h,cpp}
  src/core/DefaultBrowser.{h,cpp}
  src/core/route/RouteRules.{h,cpp}
  src/core/route/RouteHandler.{h,cpp}
  src/core/route/LocalStaticServer.{h,cpp}
  src/core/route/ProxyConfig.{h,cpp}
  src/core/download/DownloadManager.{h,cpp}
  src/core/download/DownloadTask.{h,cpp}
  src/core/download/DownloadProbe.{h,cpp}
  src/core/download/DownloadLanding.{h,cpp}
  src/core/download/AdaptivePool.{h,cpp}
  src/core/download/CookieBridge.{h,cpp}
  qml/Expressive.qml  qml/App.qml
  qml/BrowserWindow.qml
  qml/windows/{OmniboxPopup,ContextMenuWindow,PermissionDialog,TabPreviewWindow,ToastWindow}.qml
  qml/components/…              （从 Tender 复制并适配）
  qml/pages/{NewTabPage,SettingsPage,HistoryPage,BookmarksPage,DownloadsPage,RoutingPage,DiagnosticsPage}.qml
  tests/test_core.cpp  tests/test_url.cpp  tests/test_download.cpp  tests/test_route.cpp
  docs/SPEC.md  docs/UIUX.md  docs/shots/
  tools/{package.ps1,install.ps1,sync-tender-ui.ps1,fake_server?（C++ 测内实现）}
  third_party/UserChoiceLatestHash/   （M6 可选，复制 Tender 同名目录并注明来源）
```

### 5.3 模块职责

| 模块 | 职责 | 不负责 |
|---|---|---|
| `ShellController` | 主窗口注册、geometry 动画、DPI、单实例消息分发、CLI、`--grab-window` | 页面逻辑 |
| `TabManager` / `Tab` | tab 列表、active、suspend、closed stack、session 序列化 | WebView2 细节 |
| `BrowserEngine` | 引擎无关接口：`createTab/closeTab/navigate/back/forward/reload/stop/setBounds/setVisible/setZoom/find/suspend/resume/executeScript` 与事件信号 | UI 决策 |
| `WebView2Engine` | COM 生命周期、事件桥、bounds/DPI、Cookie、Profile、清理 | 路由/下载业务 |
| `RouteEngine` | 规则匹配、响应注入、本地静态服务、代理配置 | 代理服务器 |
| `DownloadManager` | 下载队列、探测、分段、续传、锁、原生回退 | 网页内下载提示 |
| `BrowserStore` | SQLite 访问（主线程）、schema/迁移、清理 | 业务 UI |
| `OmniboxService` | 输入解析、建议排序（历史 frecency + 书签 + 打开标签） | 远程搜索建议 |
| `DefaultBrowser` | HKCU 注册、默认检测、设置深链、assoc probe | 修改 HKLM |

### 5.4 引擎接口（契约）

`BrowserEngine` 暴露给 `TabManager` 的最小集（C++ 信号/槽，QObject）：

- 创建/销毁：`TabId createTab(const QString &url)`、`void closeTab(TabId)`、`void setBounds(TabId, QRect)`、`void setVisible(TabId, bool)`、`void setActive(TabId, bool)`。
- 导航：`navigate(url)`、`back()`、`forward()`、`reload(bool bypassCache)`、`stop()`；状态：`url()`、`title()`、`canGoBack/canGoForward`、`isLoading`。
- 页面操作：`setZoom(qreal)`、`find(text, {forward, matchCase, wholeWord})` + `clearFind()`、`openDevTools()`、`viewSource()`、`print()`、`closePage`。
- 生命周期：`suspend()`、`resume()`、`close()`。
- 事件：`urlChanged`、`titleChanged`、`faviconChanged`、`loadingChanged`、`historyChanged`、`newWindowRequested(url, userInitiated, disposition)`、`downloadStarting(info)`、`permissionRequested(origin, type, deferral)`、`contextMenuRequested(ctx)`、`fullScreenChanged(bool)`、`processFailed(kind)`、`navigationFailed(code, url)`、`audioStateChanged`（可选）。
- `WebView2Engine` 负责把 COM 事件转到 Qt 信号；所有 UI 更新在 GUI 线程。

标签数据模型（`Tab`）：`id`、`url`、`title`、`favicon`、`loading`、`canGoBack/Forward`、`suspended`、`zoom`、`createdAt`、`lastActiveAt`、`error`。

### 5.5 WebView2 宿主约束

- 一个进程一个环境；用户数据目录 `%APPDATA%\Breezer\WebView2\`（`EBWebView`）。**单实例**是数据目录不被并发占用的前提；第二个进程只做转发后退出。
- 每标签一个 controller；父 HWND 用宿主子窗口承载（避免同 HWND 多 controller 的 z-order 与焦点竞争）；后台标签 `IsVisible=false`，隐藏超过 5 分钟调用 `TrySuspendAsync`，切回 `Resume`。
- `Bounds` 用控件客户区物理像素（`QWindow::devicePixelRatio` × QML 逻辑矩形）；DPI 变化/跨显示器时同步 `RasterizationScale` 并重算 bounds。**不做** QML 动画插值 bounds。
- 圆角：正常状态窗口圆角 28（QML surface 裁切）+ Win11 `DWMWA_WINDOW_CORNER_PREFERENCE=ROUND` 给原生区域；最大化/贴靠圆角 0；内容区底角不得出现白边（M0 G5 截图验收）。
- 关闭顺序：`TabManager` 关全部 controller（`Close()`）→ 释放环境 → 保存 session → 退出；退出断言无 `msedgewebview2.exe` 子进程（`--quit-after` 冒烟检查）。
- 若 Runtime 缺失（`GetAvailableCoreWebView2BrowserVersionString` 失败）：启动时显示 Tender 风格错误对话框，提供“下载 Evergreen Runtime”链接；不静默降级。
- `ProcessFailed`：显示 Tender 风格错误页（可重载），不整窗崩溃。

### 5.6 线程纪律

- GUI 线程：QML、controller、WebView2 COM 回调（STA）、SQLite 读写。
- 路由文件 IO、下载 worker 在线程池；跨线程通过 queued signal；WebView2 异步事件用 `GetDeferral()`，在线程池完成后再 `Complete()`。
- 禁止在 GUI 线程做磁盘读（本地路由大文件 `CreateWebResourceResponse` 用文件流，读块在 worker）。

## 6. 浏览器功能规格

### 6.1 窗口

- 默认 1280×820，最小 760×480；记忆最后几何、最大化/贴靠状态；启动时按所在屏幕可用区校正。
- 无边框（`Qt.Window | Qt.FramelessWindowHint`），透明底；圆角/边框/阴影按 `docs/UIUX.md`。
- 8 向 resize 热区 6px（`startSystemResize`）；标题栏/标签条空白处 `startSystemMove`；双击标签条空白最大化/还原。
- 最大化/贴靠/还原动画 120ms `Expressive.curveMain`，可中断；`motion.reduced` 时为 1ms；贴靠目标：左右半屏、最大化；拖到屏幕边缘是否触发贴靠 v1 仅做左右半屏，四角不做。
- 关闭：保存 session；进行中的下载转为暂停（保留 `.part` 与条子）；不弹确认框（`browser.confirmCloseWithDownloads=true` 时确认一次）。
- 多窗口：`Ctrl+N` 新窗口；拖拽标签出条 → 新窗口（M2）；每窗口独立 tab 列表，共享同一浏览器进程/环境/Store；session 记录全部窗口。
- 托盘：无。最后一个窗口关闭即退出进程。

### 6.2 标签

- 新建：`Ctrl+T` / `+` 按钮 / 关闭最后一个标签后自动建新标签页。
- 关闭：`×` / `Ctrl+W` / 中键；关闭栈保留最近 10 条，`Ctrl+Shift+T` 重开（带原 URL，尽量懒加载）。
- 切换：`Ctrl+Tab`/`Ctrl+Shift+Tab`、`Ctrl+1..8`、`Ctrl+9`（最后一个）；滚轮在标签条上循环切换。
- 拖拽重排：按住拖动，相邻标签磁吸让位（与 Tender 任务栏/FileWindow 同款 ListModel `move` + `displaced`）；拖出标签条成新窗口（松开在窗外或向下 > 40px）。
- 宽度：默认 168，最小 96（图标 + 关闭），最大 220；标签过多时收缩到最小后标签条横向滚动（滚轮/溢出箭头）；新建标签自动滚入可视。
- 状态：加载中（favicon 位小进度环）、标题截断、favicon 失败回退站点首字母色块（由域名哈希选 `Expressive` 色）；悬停 500ms 显示独立 tool 窗口全标题 + 域名。
- 后台 suspend 策略见 §5.5；不冻结正在播放音频/下载/有表单输入的标签（`IsDocumentPlayingAudio` 或页面 `visibilityState` + 可访问性信号；实现以 WebView2 可用事件为准，M2 测试）。
- 会话恢复：启动时若 `browser.restoreSession=true` 恢复上次窗口/标签/active；异常退出（未写正常标志）时全部恢复且不加载后台标签直到激活。

### 6.3 Omnibox 与导航

输入解析（`OmniboxService`）：

| 输入形态 | 行为 |
|---|---|
| 带 `http://`/`https://`/`file://`/`breezer://` | 直接导航（`file://` 转本地静态服务，见 §8.5） |
| 已存在的本地文件/目录路径（绝对路径或 `~/`、盘符） | 打开本地 HTML 或目录预览 |
| 无空格且含 `.` 或 `localhost` 或 IPv4/IPv6/端口 | 补 `https://` 后导航；失败回退搜索 |
| 其他（含空格、中文、无点词） | 用搜索引擎搜索 |
| 以 `?` 开头 | 强制搜索 |

- 默认搜索引擎：Bing（`https://www.bing.com/search?q=%s`）；设置项可选百度/Google/DuckDuckGo；模板仅存 URL 前缀 + 查询参数。
- 建议列表（本地）：打开中的标签、书签、历史（按 `frecency`：访问次数 × 最近访问衰减）；最高 8 条；`↑↓` 选择、`Enter` 当前/首条、`Alt+Enter` 新标签、`Tab` 补全、`Esc` 关闭。v1 不做远程搜索建议。
- 地址栏显示：当前 URL（省略 scheme 与末尾 `/` 的展示形态，聚焦时显示完整）；不安全站点（http）显示“不安全”文字与警示色图标；`breezer://` 内部页显示对应名称。
- 导航失败（DNS/连接/证书/超时）：导航到 `breezer://error?code=...&url=...` 本地错误页（Tender 风格），提供重试、返回、“用 Edge 打开”；不暴露底层 COM 错误串。
- 证书错误与混合内容：不自动绕过；错误页给“返回”；DevTools 可用时按 Chromium 默认。

### 6.4 快捷键

| 快捷键 | 动作 |
|---|---|
| `Ctrl+T` / `Ctrl+W` / `Ctrl+Shift+T` | 新标签 / 关标签 / 重开最近关闭 |
| `Ctrl+Tab` / `Ctrl+Shift+Tab` / `Ctrl+1..9` | 切换标签 |
| `Ctrl+N` | 新窗口 |
| `Ctrl+L` / `Alt+D` | 聚焦地址栏（全选） |
| `Ctrl+F` / `Ctrl+G` / `Shift+Enter` | 查找 / 下一个 / 上一个 |
| `F5` / `Ctrl+R` / `Ctrl+Shift+R` | 刷新 / 刷新 / 忽略缓存刷新 |
| `Alt+←` / `Alt+→` | 后退 / 前进 |
| `Esc` | 优先级：关浮层 → 关查找条 → 停止加载 → 退出页面全屏 → 退出窗口全屏 |
| `Ctrl+D` | 收藏当前页 |
| `Ctrl+H` / `Ctrl+J` | 历史 / 下载 |
| `Ctrl+O` | 打开本地 HTML/目录 |
| `Ctrl+=` / `Ctrl+-` / `Ctrl+0` | 放大 / 缩小 / 重置 |
| `F11` | 窗口全屏（保留 chrome） |
| `F12` / `Ctrl+Shift+I` | DevTools（受 `browser.devTools` 控制） |
| `Ctrl+U` | 查看源代码 |
| `Ctrl+P` | 打印 |
| `Ctrl+Shift+Delete` | 清浏览数据（打开设置对应区） |

- 双通道：页面焦点走 WebView2 `AcceleratorKeyPressed`；chrome/QML 焦点走 QML `Shortcuts`；两处实现同一张动作表，避免重复触发。安装后不做全局热键（不抢 Tender 的 Win/Alt 钩子）。

### 6.5 页面能力

- **页内查找**：查找条（布局内，推低内容区）；输入 150ms 防抖；显示 `n/总`；`Enter` 下一个、`Shift+Enter` 上一个、`Esc` 关闭并还焦点给页面；无结果用 `Expressive.error` 标示。实现优先 `CoreWebView2.Find` API，M0 确认；不可用则 CDP 检索 + 自绘高亮（若仍不可用，降级 `window.find`）。
- **缩放**：控制器 `ZoomFactor`；范围 25%–500%；按 host 存 `zoom` 表；缩放时地址栏右侧短暂显示 `125%` 徽标（1.5s 淡出）。
- **HTML5 全屏**：`ContainsFullScreenElementChanged(true)` → 窗口进入全屏并隐藏标签条/工具栏/书签栏，WebView2 bounds 覆盖可用区；`false`/`Esc` 还原。`F11` 为窗口全屏（保留 chrome）。不进入独占全屏。
- **DevTools**：`OpenDevToolsWindow()` 打开独立窗口；F12 可开关；`browser.devTools=false` 时禁用快捷键与菜单项（右键“检查”同样禁用）。
- **查看源代码**：通过 CDP `Page.getResourceContent` 取主文档源码，在 `breezer://view-source?url=...` 内部页展示（等宽、行号、全选/复制）；失败回退对 URL 加 `view-source:` 尝试。
- **打印**：`ShowPrintUI`（系统打印对话框）；PDF 由 WebView2 内置查看器渲染；打印/保存 PDF 走 WebView2。
- **右键菜单**：接管 `ContextMenuRequested`，用自绘菜单（独立窗口）；项按上下文：链接（新标签打开 / 新窗口打开 / 复制链接 / 复制地址）、图片（新标签打开图片 / 图片另存为 / 复制图片地址）、选区（剪切/复制/粘贴/全选）、页面（后退/前进/刷新/打印/查看源代码/检查）；编辑命令走 CDP `Input.dispatchKeyEvent` 或页面 `document.execCommand` 双路兜底；菜单项用快捷键文字右对齐。
- **外部协议**：`NavigationStarting` 遇到非 `http/https/file/breezer` 且非 `about:` 的 scheme（`mailto:`、`magnet:`、`tel:`、`weixin:` 等）：取消导航 → 弹确认（“在外部应用中打开 xxx？”+ 记住选择）→ `ShellExecuteW`；未记住前每次确认；不允许页面静默拉起未知协议。
- **权限**：`PermissionRequested`（摄像头、麦克风、位置、通知、剪贴板读取、屏幕共享等）：Tender `Dialog` 弹窗显示 origin、权限名、动作；按钮「阻止 / 仅此一次 / 始终允许」；持久化到 `permissions` 表并调 WebView2 对应 permission state（若 API 支持）；未响应/关闭 = 阻止。屏幕共享若 WebView2 不支持 `getDisplayMedia`，在权限提示中说明并拒绝。
- **新窗口 / 弹窗**：`NewWindowRequested`：`userInitiated=true` 且 `disposition` 为 foreground-tab/new-window 时，按设置开新标签或新窗口（默认新标签；`window.open` 带 features 时新窗口）；`userInitiated=false` 一律拒绝并在状态区提示“已阻止弹窗”；同页重复弹窗不弹确认。
- **自动填充 / 密码**：启用 WebView2 Profile 的通用自动填充与密码保存（`IsGeneralAutofillEnabled` / `IsPasswordAutosaveEnabled`，M0 核对 API 名称）；不自研、不导入其他浏览器密码库；清浏览数据可清除。
- **失败恢复**：`ProcessFailed` → 当前标签错误页 + “重新加载”；不丢其他标签。

### 6.6 内部页与内部路由

| 路由 | 类型 | 说明 |
|---|---|---|
| `breezer://newtab` | QML 页 | 新标签页（隐藏内容 HWND），地址栏显示 `新标签页` |
| `breezer://settings` | QML 页 | 外观 / 浏览器 / 下载 / 路由与代理 / 默认浏览器 / 数据 / 关于 |
| `breezer://history` | QML 页 | 搜索、按日分组、删除单条/清空 |
| `breezer://bookmarks` | QML 页 | 搜索、编辑、删除、打开 |
| `breezer://downloads` | QML 页 | 进行中 + 历史、继续/暂停/取消/打开/打开所在文件夹 |
| `breezer://routing` | QML 页 | 规则列表/编辑、测试框、命中日志、代理 |
| `breezer://diagnostics` | QML 页 | 版本、引擎、codec/API 自检、复制报告 |
| `breezer://blocked` | 路由响应 HTML | 命中屏蔽规则时由 `RouteHandler` 返回（保持原 URL） |
| `breezer://error` | 路由响应 HTML | 导航失败/代理不可达/被阻止的 Google 登录页 |
| `breezer://view-source` | QML 页 | 源码查看 |

- 内部 QML 页的切换不创建 WebView2 标签；每个"内部页"在标签里记录类型 + 参数，刷新/前进后退在内部页里禁用或走页面内按钮，切到普通 URL 时复用/新建 controller。
- 内部路由不经过 `WebResourceRequested` 的 http/https 过滤；`blocked/error/view-source` 由 `RouteHandler` 直接响应（`CreateWebResourceResponse`），`WebView2 NavigationStarting` 看到 `breezer://` 时由宿主放行并转本地服务（M0 确认自定义 scheme 响应可用，即用本地 HTTP 回环映射替代也可，实现时二选一写入 HANDOFF）。

## 7. 数据与配置

### 7.1 `config.ini`（QSettings IniFormat，`%APPDATA%\Breezer\config.ini`）

| 键 | 默认 | 取值 / 说明 |
|---|---|---|
| `theme.mode` | `system` | `system` / `light` / `dark` |
| `accent` | `cobalt` | Tender 20 色名（`Expressive` 同表） |
| `motion.reduced` | `false` | 减少动效 |
| `browser.homepage` | `breezer://newtab` | 启动主页 |
| `browser.searchEngine` | `bing` | `bing` / `baidu` / `google` / `duckduckgo` |
| `browser.restoreSession` | `true` | 启动恢复上次会话 |
| `browser.devTools` | `true` | 允许 F12 / 检查（发布版可在设置关） |
| `browser.bookmarksBar` | `true` | 显示书签栏 |
| `browser.downloadDir` | `%USERPROFILE%\Downloads` | 下载目录 |
| `browser.downloadStreams` | `4` | 单任务流数上限 1–16 |
| `browser.downloadConcurrency` | `3` | 并发下载任务 1–8 |
| `browser.confirmCloseWithDownloads` | `false` | 关窗有进行中下载时确认 |
| `browser.lastZoom?` | — | 不进 config，见 `zoom` 表 |
| `window.geometry` | 空 | `x,y,w,h`（QSettings 写字符串；空则默认 1280×820 居中） |
| `window.maximized` | `false` | 启动恢复最大化 |
| `routing.enabled` | `true` | 总开关（无规则时也无开销） |
| `proxy.mode` | `system` | `system` / `direct` / `custom` |
| `proxy.host` / `proxy.port` | 空 / 0 | `custom` 时必填；支持 `http` 主机端口，`socks5://` 由 M0 确认 |
| `proxy.bypass` | `localhost,127.0.0.1` | 分号/逗号分隔 |
| `proxy.restartNoticeShown` | `false` | 改代理需重启提示只弹一次 |
| `assoc.takeoverHtml` | `false` | 可选接管 `.html/.htm` |
| `assoc.prompted` | `false` | 首次设为默认引导只弹一次 |
| `window.tabs.dragOut` | `true` | 标签拖出成新窗口 |
| `history.maxItems` | `5000` | 超出裁剪最旧 |

### 7.2 `browser.db`（SQLite，`%APPDATA%\Breezer\browser.db`，WAL + busy_timeout）

```sql
CREATE TABLE IF NOT EXISTS history(
  url TEXT PRIMARY KEY,
  title TEXT NOT NULL DEFAULT '',
  visit_count INTEGER NOT NULL DEFAULT 1,
  first_visit INTEGER NOT NULL,
  last_visit INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_history_last ON history(last_visit DESC);

CREATE TABLE IF NOT EXISTS bookmarks(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  title TEXT NOT NULL,
  url TEXT NOT NULL,
  in_bar INTEGER NOT NULL DEFAULT 1,
  position INTEGER NOT NULL DEFAULT 0,
  created_at INTEGER NOT NULL,
  UNIQUE(url)
);

CREATE TABLE IF NOT EXISTS downloads(
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  url TEXT NOT NULL,
  target_path TEXT NOT NULL,
  total INTEGER NOT NULL DEFAULT 0,
  received INTEGER NOT NULL DEFAULT 0,
  state TEXT NOT NULL,          -- queued|probing|active|paused|finalizing|done|failed|canceled
  engine TEXT NOT NULL,         -- segmented|native
  error TEXT NOT NULL DEFAULT '',
  created_at INTEGER NOT NULL,
  finished_at INTEGER NOT NULL DEFAULT 0
);

CREATE TABLE IF NOT EXISTS zoom(
  host TEXT PRIMARY KEY,
  factor REAL NOT NULL
);

CREATE TABLE IF NOT EXISTS permissions(
  origin TEXT NOT NULL,
  permission TEXT NOT NULL,
  decision INTEGER NOT NULL,    -- 1 allow, 2 block
  updated_at INTEGER NOT NULL,
  PRIMARY KEY(origin, permission)
);
```

- `history` 写入：导航完成且非 `breezer://`、非私密/内部页；同 URL upsert（count+1, last_visit=now, title 更新）；超过 `history.maxItems` 按 `last_visit` 裁剪。
- `downloads` 记录在下载状态变更时 upsert；重启时：`active/probing/queued` 改为 `paused`（可点继续，走 part 续传）；`done` 保留。
- 清浏览数据：清 history / cookies+cache（`Profile.ClearBrowsingDataAsync` 或删除 WebView2 数据需先关闭所有 controller 并重启环境）/ downloads 记录（不删已完成文件，提示）；逐项确认。

### 7.3 `session.json`（`%APPDATA%\Breezer\session.json`）

```json
{"version":1,"cleanExit":true,"windows":[
  {"geometry":[120,90,1280,820],"maximized":false,"activeIndex":0,
   "tabs":[{"url":"https://example.com/","title":"Example","internal":""}]}
]}
```

- 标签创建/关闭/导航/切窗口后 2s 防抖写；正常退出写 `cleanExit:true`；启动读失败/损坏 → 忽略并重建。
- 恢复时仅加载 active 标签；其余懒创建 controller（占位标签），首次激活时才 `createTab`。

### 7.4 目录

```
%APPDATA%\Breezer\
  config.ini
  browser.db
  session.json
  routing.json
  WebView2\           (EBWebView profile: cookies/cache/passwords)
  downloads\          (可选：若用户选默认下载到应用目录，不强制)
```

## 8. 路由与代理

### 8.1 Block 取舍（定案）

| 取 | 舍 |
|---|---|
| 规则模型（主机/关键字匹配）、规则开关与持久化 | 本地转发代理服务器（8888）与 CONNECT 隧道：HTTPS 内无法返回 HTML，只能断连接；MITM 要根证书，不做 |
| 独立屏蔽页 + 占位符替换（重画 Tender 风格） | 本地 8889 屏蔽页服务器与端口管理 |
| 去重命中历史 + “屏蔽此站”快捷动作 | 端口占用检测/`taskkill` 抢端口/改系统代理 |
| 单实例、规则热更新思路 | PyQt GUI、Python socket/线程模型 |

### 8.2 规则文件 `routing.json`

```json
{
  "version": 1,
  "rules": [
    {"id":"r-ads","enabled":true,"match":"keyword","pattern":"ads",
     "scope":"subresource","action":"block"},
    {"id":"r-example","enabled":true,"match":"host","pattern":"example.com",
     "scope":"document","action":"localSite",
     "target":"D:/sites/example","fallback":"index.html"},
    {"id":"r-blocked","enabled":true,"match":"keyword","pattern":"tiktok",
     "scope":"document","action":"localPage",
     "target":"D:/pages/blocked.html"}
  ]
}
```

- `match`：`host`（精确主机，忽略大小写）、`hostSuffix`（`.example.com` 及自身）、`keyword`（URL 子串，忽略大小写）、`glob`（`*`/`?`，对完整 URL）、`regex`（完整 URL，RE2 风格、超时保护）。
- `scope`：`document`（仅主文档/iframe 导航）、`subresource`（脚本/图片/XHR/媒体等）、`all`。
- `action`：
  - `block`：document → 内置 Tender 风格屏蔽页（状态 200，`Content-Type: text/html`；显示主机、命中模式、规则名）；subresource → 状态 403 空体。
  - `localPage`：读取 `target` 单个 HTML（含 `{{HOST}}`、`{{URL}}`、`{{RULE}}` 占位符），200 返回；相对资源由站点自身 URL 解析（需要整站资源用 `localSite`）。
  - `localSite`：`target` 为目录根；`pattern` 匹配 host 后，把请求 URL 的 path 映射到目录；MIME 表（html/htm/css/js/mjs/json/svg/png/jpg/jpeg/gif/webp/ico/woff/woff2/ttf/wasm/mp4/webm/mp3/wav/ogg/pdf/txt）；无扩展名且文件不存在时回退 `fallback`（默认 `index.html`）；支持单区间 `Range`（206/416）与 `HEAD`；拒绝 `..`、绝对路径、符号链接逃逸；响应保留**原 URL/origin**。
  - `redirect`：仅 document；在 `NavigationStarting` 取消并导航到目标 URL（`target` 支持占位符）；subresource 不做 redirect（避免循环）。
- 优先级：规则按文件顺序，**首个匹配生效**；设置页可上/下移。
- 热重载：`routing.json` 修改 / 设置页保存后立即生效；编译后的匹配器只在有启用规则时参与请求（全局 `routing.enabled=false` 或规则为空直接放行）。
- 命中日志：内存环形 200 条 `{time, host, url(去查询串), ruleId, action, scope}`；不写盘；设置页展示最近 100 条，可清空。

### 8.3 引擎内路由实现（`WebResourceRequested`）

- `AddWebResourceRequestedFilter(L"http://*", ALL)`、`https://*`、`*`（M0 决定用 `http/https` 分开过滤还是通配后跳过内部 scheme）；只处理 `http/https`。
- 匹配命中 → `GetDeferral()` → 线程池读文件/构造响应 → 回到 GUI 线程 `CreateWebResourceResponse` + `Complete()`；未命中直接放行。
- 响应头：`Content-Type`、`Content-Length`、`Cache-Control: no-store`（localPage/localSite 默认 no-store 便于调试，可配）、`Access-Control-Allow-Origin: *`（仅 localSite 脚本/模块需要时；M0 测试后定）、`Content-Range`/`Accept-Ranges`。
- **边界与兜底**：WebView2 文档指出 `WebResourceRequested` 不覆盖由 Service Worker/内部缓存直接应答的请求（M0 实测确认）。若绕过：对启用规则的主机在 `Page.addScriptToEvaluateOnNewDocument` 阶段注销/绕过 SW，或每标签用 CDP `Fetch.enable` 拦截；二选一后写入 HANDOFF；无法可靠拦截时在设置页明示“该站点由 Service Worker 提供服务，路由可能不生效”。
- 不拦截 `breezer://`、`file://`、`devtools://`。
- 安全：本地文件路径必须经 `QDir::cleanPath` + 根目录前缀检查；只读；单文件读取上限（如 512MB 流式读，不整读内存）；不执行本地目录里的可执行文件。

### 8.4 出口代理（Upstream proxy）

- `proxy.mode`：
  - `system`（默认）：WebView2 跟随系统代理；下载引擎同样读系统代理（QtNetwork `QNetworkProxyFactory::systemProxyForQuery` / `QNetworkProxyFactory::setUseSystemConfiguration(true)`）。
  - `direct`：`AdditionalBrowserArguments` 传 `--no-proxy-server`（或等效）；下载引擎 `QNetworkProxy::NoProxy`。
  - `custom`：`--proxy-server=<scheme>://host:port` + `--proxy-bypass-list=<bypass>`；下载引擎显式 `QNetworkProxy`（同 host/port/bypass）。支持 HTTP 代理；SOCKS5 可选（M0 确认 Chromium/WebView2 与 QtNetwork 行为一致后再写进设置页）。
- 修改代理需重建 WebView2 环境；实现为“保存后提示重启浏览器生效”，重启后生效；不在运行中强行换环境导致所有标签丢状态。
- **失败语义**：自定义/系统代理不可达时，导航失败进入 `breezer://error?code=proxy`，页面说明“代理不可达（host:port）”，按钮：重试 / 改代理设置 / 切直连（显式动作）；下载失败报代理错误，**绝不静默改直连**。
- 浏览器自身更新/遥测无网络请求（无遥测，无需代理）。

### 8.5 本地静态服务（直接打开本地 HTML / 目录）

- 仅当用户 `Ctrl+O`、拖入 `.html`、命令行 `--open <path>` 或标签输入本地路径时惰性启动；退出即停。
- 绑定 `127.0.0.1:0`（随机端口），URL 含一次性随机 token 路径前缀（防本机其他进程/网页探测）；根目录 = 被打开文件所在目录或指定目录；仅允许该根内文件；只读；GET/HEAD；MIME 同 §8.2；支持 Range；`index.html` 目录索引；不列目录。
- 目的：避免 `file://` 下 ES module / fetch / CORS 不可用，也不重蹈原型的“临时文件 + `<base>` 注入”丢 origin。地址栏显示 `file:///...` 原始路径（展示层），实际 WebView2 加载本地服务 URL 并在内部页映射回显示。
- 与 `localSite` 的分工：路由规则替换站点走 §8.3（保留原 origin）；用户主动打开本地文件走本节。

### 8.6 设置页“路由与代理”

- 规则列表：启用开关、匹配徽标（`host: example.com`）、动作徽标（本地站点 / 屏蔽 / 本地页 / 重定向）、编辑、删除、上移下移、新建。
- 新建/编辑对话框：匹配类型下拉、模式输入、作用域下拉、动作下拉、目标（文件/目录选择或 URL）、占位符提示；保存后即时生效；校验正则/路径存在性。
- 测试条：输入 URL → 显示命中规则与将执行的 action（不实际发请求）。
- 命中日志列表 + 清空；“屏蔽此站”快捷按钮（从日志/地址栏安全信息弹出？仅日志内）。
- 代理区：分段（跟随系统 / 直连 / 自定义）、host/port/bypass 输入、保存后重启提示、状态说明。
- 验收：`--route-test <url>`（输出 JSON：规则、action、目标、是否命中）；本地站点 `mp4` Range 206；遍历 403；关闭规则后页面正常；自定义代理不可达错误页且不直连。

## 9. 下载器

### 9.1 Flower 取舍（定案）

| 取（语义移植到 C++） | 舍 / 改 |
|---|---|
| `HEAD` 先行；不老实则 `Range: bytes=0-0` 探测总长与分段能力 | Python / PySide6 / Fluent UI / `urllib` |
| `Spans` 并集；重试从盘上前沿继续 | 单链接下载页（改浏览器下载队列/下载页） |
| `.part` + `<file>.part.json` + 身份校验（url/length/sha256）；长度与覆盖满足才原子改名 | 固定代理 `127.0.0.1:7897`（改全局代理配置） |
| `<file>.part.lock` 排他锁（进程死自动释放） | 默认上限 16 流（浏览器默认 4，可 1–16） |
| 自适应流数：起 2、停滞后减且不再爬、加流 5s 观察 5% 增益；4 MiB 最小窗口；每流 4 块；256 KiB 块 | 小文件不启动分段/不写 sidecar（< 4 MiB 或服务器不支持 Range → 单流） |
| 暂停留 part、取消删 part；被杀/断电留 part | 单任务串行 → 下载队列（默认并发 3） |
| 显式代理，失败不直连；强制关 `proxy_bypass` | 只带 UA → 需带 Cookie/Referer（WebView2 登录态） |
| 可选 sha256；事件/退出码契约 | 浏览器内事件直接给下载页；CLI 仅探针用 |

### 9.2 混合下载决策

触发点：`DownloadStarting` 事件（含 `Uri`、建议文件名、`IsUserInitiated`、`DownloadOperation`）。

| 条件 | 走向 |
|---|---|
| `http/https` GET；探测总长 ≥ 4 MiB；`Accept-Ranges: bytes` 且 0-0 探测 206；能取到同域 Cookie（可选） | **自研分段引擎**：`Handled=true`、`Cancel=true`，入队 `DownloadTask`（`engine=segmented`） |
| `blob:` / `data:` / POST / 无 URL / 探测失败 / Range 被忽略 / 响应为 HTML 登录页 / 403/401 | **WebView2 原生**：`Handled=true`，`ResultFilePath=<最终名>.part`，跟踪 `DownloadOperation`（`StateChanged`/`BytesReceivedChanged`），完成改名；失败保留或删除按状态 |
| 用户在设置关闭“分段下载” | 全部原生 |
| 自研引擎下载中途遇 401/403/HTML/内容类型与预期不符 | 标记失败并提示“回退原生重下？”或自动回退原生（一次），避免把登录页存成文件 |

- Cookie 获取：`CookieManager.GetCookiesAsync(uri)` → 拼 `Cookie` 头仅对同 host；`Referer` 取发起页；`User-Agent` 取 WebView2 设置值；不存 Cookie 到盘（仅内存任务期间）。
- 原生回退的文件名与冲突处理与自研一致；原生`.part` 若失败残留，启动时按 `.part` 清理/续传策略处理（原生路径不跨次续传，文档注明）。

### 9.3 分段引擎规格（C++）

- `DownloadProbe`：HEAD → 失败/无长度/无 `Accept-Ranges` → `Range: bytes=0-0`；206 解析 `Content-Range: bytes 0-0/total`；200 取 `Content-Length`；文件名 `Content-Disposition`（RFC 5987 `filename*` 优先）→ URL 末段 → `download.bin`；Windows 非法字符/控制字符清洗、去首尾空格与点；重名 `name (1).ext`。
- `DownloadLanding`：
  - `Spans` 并集（锁保护）；`end_of_run(start)` 为续传前沿。
  - 文件布局：`<目标>.part`（与真名同目录）+ `<目标>.part.json`（`version/source/size/sha256/ranges/updated_at`）+ `<目标>.part.lock`。`source` 记录用户原始 URL（非重定向后的签名地址）。短标签随机 token 用于多任务同名隔离？规则：目标文件已确定且加锁；同名冲突先选新名，不存在两个任务写同一 `.part`。
  - 每块写完 `flush` 后才加入并集；每 2s 持久化条子；重试从 `end_of_run` 读。
  - 锁：Windows `LockFileEx` 非阻塞锁 1 字节；拿不到锁不碰盘。
  - 原子收尾：`spans.bytes == size` 且 `covers(0,size)` → 校验（若有 sha256）→ `MoveFileExW(..., MOVEFILE_REPLACE_EXISTING)`；失败保持 `.part` 并报错。
  - 重启接管：目标存在 `.part.json` 且 `.part` 存在 → 校验 `source/size/sha256` → 命中则从已有范围续；不符则删两边重来。
  - 暂停：停止 worker，保留 part/条子/锁释放；继续：重新接管；取消：停 worker 后删除 part + 条子 + 锁（锁文件随句柄关闭）；关窗/退出：暂停。
- `AdaptivePool`：参数 `START_STREAMS=2`、`MAX_STREAMS=16`（默认目标 4）、`MIN_WINDOW_BYTES=4 MiB`、`CHUNKS_PER_STREAM=4`、`STREAM_CHUNK=256 KiB`、`WINDOW_ATTEMPTS=3`、`WINDOW_RETRY_WAIT=0.5s*attempt`、`ADAPT_INTERVAL=1s`、`ADAPT_SETTLE=5s`、`ADAPT_GAIN=0.05`、`RATE_WINDOW=5s`。416 → 标记探测过期并重新 probe 一次，不反复重试。
- 传输：QtNetwork `QNetworkAccessManager`（或封装）显式代理 + 禁缓存 + `Range` 原始头；`QNetworkReply::readyRead` 流式写；TLS 校验默认开启（不跳过证书错误）。
- 并发与限速：全局下载任务并发 ≤ 3；不设全局限速 v1（每任务流数设置即可）；下载页显示每条速度（5s 滑动窗口）与总速度。
- 持久化：`downloads` 表记录；启动时将未完成 `active/probing/queued` 标 `paused`。

### 9.4 下载页/交互

见 `docs/UIUX.md` §4.8：进行中列表（名称、来源 host、进度条、速度、剩余时间、暂停/继续/取消）、历史列表（完成/失败/取消；打开文件/打开所在文件夹/重试/清除记录）；新下载开始时可弹出右下角轻提示（不抢焦点）；完成后提示（可关）；失败显示原因（代理/403/磁盘/校验）。
- “打开所在文件夹”：`explorer.exe /select,<path>`；若 Tender 在运行且用户偏好，可后续通过 Tender 文件窗口（v1 不依赖 Tender）。
- 文件已存在：默认自动重命名 `(1)`；不在 UI 弹冲突框 v1。

### 9.5 CLI 探针

`Breezer.exe --download-probe <url> --download-out <dir> --download-probe-json <file> [--no-proxy|--proxy host:port] [--streams N] [--sha256 HEX]`：后台无窗跑完写 JSON（`probe/resumed/progress/done/stopped/failed` 事件数组 + 结果路径），退出码沿用 `0 成功 / 1 失败 / 2 校验不符 / 130 中断`；用于自动化验收，不开 GUI。

### 9.6 验收

- 移植 Flower 合同测试：206 / 忽略 Range 的 200 / 半截断 / 416 / 停滞降流 / 健康涨流 / kill 后续传 / 锁冲突不写盘 / 身份不符丢弃 / 取消删 part / 暂停留 part / sha256 失败退出码 2。
- 实机：100MB+ 文件多流完成且 sha256 与源一致；下载中杀进程重启 → 从盘上前沿继续；关窗 → 暂停；有 Cookie 的站点下载成功；blob 下载回退原生成功；代理不可达报错不直连；完成后目录无 `.part*` 残留；真名文件从不半截。

## 10. 默认浏览器与系统集成

### 10.1 注册（全部 HKCU，幂等）

| 键 | 值 |
|---|---|
| `HKCU\Software\Classes\Breezer.URL` | `(Default)=Breezer 文档`；`URL Protocol=""`；`DefaultIcon=(exe,0)` |
| `...\Breezer.URL\shell\open\command` | `"<exe>" --open-url "%1"` |
| `HKCU\Software\Classes\Breezer.html` | 可选，`.html/.htm` 的 ProgID |
| `...\Breezer.html\shell\open\command` | `"<exe>" --open "%1"` |
| `HKCU\Software\Classes\Breezer.pdf` | `Breezer PDF 文档`、`DefaultIcon=(exe,0)` |
| `...\Breezer.pdf\shell\open\command` | `"<exe>" --open "%1"` |
| `HKCU\Software\Breezer\Capabilities` | `ApplicationName=Breezer`、`ApplicationDescription=…`、`ApplicationIcon=<exe>,0`；`URLAssociations` 下 `http`=`Breezer.URL`、`https`=`Breezer.URL`；`FileAssociations`：`.pdf`=`Breezer.pdf`（恒声明），`.html`/`.htm`=`Breezer.html`（仅当 `assoc.takeoverHtml`） |
| `HKCU\Software\Classes\.pdf\OpenWithProgids` | `Breezer.pdf`（恒声明，用于「打开方式」与系统设置选择） |
| `HKCU\Software\RegisteredApplications` | `Breezer = Software\Breezer\Capabilities` |

- 每次启动幂等确保能力键存在（仅首次或版本升级写；不覆盖用户选择的默认）。
- 可选 `.html`：默认关闭；设置页开关；关闭时移除对应 `FileAssociations` 与 `.html` 的 OpenWith 声明（不删用户 UserChoice）。
- 卸载：`--uninstall-cleanup` 删除上述自建键，不删 `%APPDATA%` 用户数据（除非显式 `--purge`）。

### 10.2 设为默认流程

1. 设置页“默认浏览器”卡片：显示当前是否默认（`IApplicationAssociationRegistration::QueryCurrentDefault(L"https", AT_URLPROTOCOL, AL_EFFECTIVE)`，失败回退读注册表 `Shell\Associations\UrlAssociations\https\UserChoice` / `UserChoiceLatest` 的 ProgId），按钮「设为默认浏览器」→ `ShellExecute` 打开 `ms-settings:defaultapps?registeredAppUser=Breezer`（不支持则退回 `ms-settings:defaultapps`），并附图示说明“在列表中找到 Breezer → 设为默认”。同一卡片另列 `.pdf` 状态与「设为默认 PDF…」按钮（同样走系统设置）。**实测（2026-12-26，build 26300）**：`UCPD.sys`（User Choice Protection Driver）运行中，普通进程对 `.pdf` 的 `UserChoice` / `UserChoiceLatest` 执行 `RegSetValueEx` 返回 `ERROR_ACCESS_DENIED`；`IApplicationAssociationRegistration::SetAppAsDefault("Breezer", ".pdf", AT_FILEEXTENSION)` 虽返回 `S_OK` 但不改变有效默认（仍 `MSEdgePDF`）；删除 `UserChoice*` 后 Shell/系统会按缓存自动修复回 `MSEdgePDF`，HKCU `.pdf` 类默认不生效。因此 `.pdf` 不做静默接管，只注册处理程序，由用户在 Windows 默认应用设置中确认。
2. **可选加速路径（M6 spike，不阻塞主路径）**：复用 Tender `third_party/UserChoiceLatestHash` 计算并写 `UserChoice/UserChoiceLatest`（仅用户点击“一键设为默认”时）。注意 Tender 现有实现针对 `Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts\`（扩展名），而协议在 `HKCU\Software\Microsoft\Windows\Shell\Associations\UrlAssociations\http|https\`；必须先写 `--assoc-probe` 在本机 build 26300 上验证哈希算法与键位，再决定是否启用。失败/被系统忽略则只保留步骤 1，并在 UI 不提示“一键成功”。**M6 实测（2026-12-25）**：对本机现有 `https`/`http` UserChoiceLatest 哈希（`8t+J6ILY8Eg=` / `usmNk9P7bTs=`）尝试 assoc=`https`/`http` 与三种 salt 排列均不匹配 → **不启用 UserChoiceLatest 写入**，仅保留 Settings 深链。
3. 启动时检查默认状态（不弹窗）；设置页卡片显示“当前不是默认浏览器”并给按钮；系统更新重置后同样只做非打扰提示。
4. `--assoc-probe <file>`：输出能力键存在性、当前默认 http/https ProgId、命令字符串、`.html` 状态、`.pdf` 处理程序声明与当前默认 PDF ProgId（`pdfProgIdExists` / `pdfAssociationDeclared` / `pdfUserChoice` / `pdfUserChoiceLatest` / `pdfDefaultProgId` / `pdfDefault`）；只读（不写 UserChoice）。

### 10.3 命令行与单实例

- 语法：`Breezer.exe [--open-url <url>] [--open <path>] [--new-tab <url>] [--new-window <url>] [--incognito]`（incognito 可在 M3 之后评估，v1 不承诺）；无参数启动新标签页（或恢复会话）。
- 单实例：`QLocalServer("Breezer.SingleInstance")`、`UserAccessOption`；先 200ms 探测连接已有实例，成功则发送消息后退出；消息格式（纯文本行，禁止控制字符）：
  - `open-url:<url>\n`
  - `open:<path>\n`
  - `new-tab:<url>\n`
  - `new-window:<url>\n`
  - `settings\n`
  - `activate\n`
- URL 只接受 `http/https`；`--open` 路径存在性校验；转发失败按“启动新实例”处理（现有实例忙/关闭中）。
- `--grab-window <objectName> --grab-file <png> [--grab-delay ms]`：抓 QML 窗口（沿用 Tender 验收方式）。
- `--compat-probe <json>`、`--route-test <url>`、`--download-probe …`、`--assoc-probe <json>`、`--probe <json>`（标签/引擎/DPI/状态）、`--quit-after <ms>`、`--no-route` 等冒烟开关。

### 10.4 与 Tender 的关系（不修改 Tender）

- 浏览器是普通顶层窗口 → Tender 的 `WindowTracker` 自动枚举进 metro 任务栏 / Alt+Tab / 切换器；只需正确 AppUserModelID、窗口标题、exe 图标。
- 铜雀应用锁：用户可在 Tender 规则里添加 `Breezer.exe`（Tender 现有能力，无需浏览器配合）。
- Tender 截图/OCR 可抓屏幕上的浏览器内容（无需浏览器配合）。
- Tender 的 `Win+方向`/贴靠只作用于 Tender 自己的窗口：浏览器自己实现窗口贴靠/最大化；Tender 自研 SnapAssist 是否纳入第三方窗口在 M6 验证；若需要改 Tender，须单独向用户申请，默认不改。
- 不共享 `config.ini`；首次启动可读取 Tender 的 `theme.mode`/`accent` 作为初始外观（只读，之后独立）。

## 11. 兼容性

### 11.1 引擎能力（浏览器依赖 WebView2 Runtime，不自行打包内核）

| 能力 | 方案 / 说明 | 验证 |
|---|---|---|
| H.264/AAC/MP4、VP9/Opus、AV1、MSE | Edge 运行时自带 | `--compat-probe`；B 站/YouTube |
| HEVC | 依赖系统 HEVC 扩展；不支持时站点能力探测失败 → 降清晰度 | B 站 4K/HEVC 档实测 |
| DRM / EME（Widevine/PlayReady） | 不承诺；按站点实测 | 腾讯/爱奇艺/Netflix 探测，失败给“用 Edge 打开” |
| WebGL/WebGL2/WebGPU、WASM、WebRTC、Service Worker、IndexedDB、WebSocket、File System Access、WebAuthn | Chromium 159 原生；逐项自检 | 诊断页 + 真站矩阵 |
| 摄像头/麦克风/屏幕共享 | PermissionRequested + 系统权限；屏幕共享以 WebView2 支持为准 | 腾讯会议 Web / Meet |
| PDF / 打印 | WebView2 内置 PDF、`ShowPrintUI` | 打开 PDF + 打印预览 |
| 中文输入法 / 拖放 / 剪贴板 / 自动填充 | WebView2 原生 + 设置项 | 手工用例 |
| 通知 | PermissionRequested；宿主通知 API 可用则接，否则拒绝说明 | 通知测试页 |

### 11.2 真站验收矩阵（M2 起逐项记录结果到 `docs/HANDOFF.md`）

| 站点 / 能力 | 必测点 | 失败回退 |
|---|---|---|
| B 站 | 播放、有声、1080p、全屏、弹幕、切清晰度 | 升级 WebView2 Runtime；降清晰度 |
| YouTube（免登录） | 播放、全屏 | 用 Edge 打开 |
| 抖音 / 知乎 / 微博 | 滚动加载、登录（非 Google）、视频 | 用 Edge 打开 |
| 腾讯视频 / 爱奇艺 / Netflix | DRM 探测 | 用 Edge 打开 |
| 腾讯会议 Web / Google Meet | 摄像头、麦克风、共享屏幕（如支持） | 用 Edge 打开 |
| 百度地图 / 高德 | WebGL 地图、拖拽缩放 | 用 Edge 打开 |
| Photopea / Figma | WASM、Canvas、文件拖入 | 用 Edge 打开 |
| 百度网盘 / 大文件下载 | 登录态下载、blob/POST 回退 | 原生下载 |
| 本地静态站 | CSS/JS/MJS/WASM/MP4 Range | — |
| 银行 U 盾 / IE-only | 明确不支持 | 用 Edge 打开 |

### 11.3 “用 Edge 打开”回退

- 位置：错误页、右键菜单、地址栏“安全信息”菜单、`accounts.google.com` 检测提示。
- 实现：`ShellExecuteW` 打开 `msedge.exe`（找不到 Edge 则系统默认浏览器）；携带当前 URL；不改变本浏览器的默认状态。
- 自动提示：检测到 `accounts.google.com` / Google 登录流程时，在页面顶部显示一次性信息条（布局内），文案“该站点限制内置浏览器登录，建议用 Edge 打开”，按钮“用 Edge 打开 / 忽略”；不阻断页面。

## 12. 里程碑与验收

| 里程碑 | 交付 | 验收（必须留存结果） |
|---|---|---|
| **M0-a 引擎探针** | 最小 WebView2 壳；`--compat-probe`；B 站实测；DPI/圆角截图 | G1/G5 通过：B 站播放/1080p/全屏/弹幕；probe 中 `msAvc/msAac=true`；150% 截图无白边错位 |
| **M0-b 三接口探针** | `WebResourceRequested` main doc + Range；`DownloadStarting` 取消/回退；`--proxy-server`；`--download-probe` 骨架 | G2/G3/G4 通过；确认 SW 缓存边界；输出示例 JSON |
| **M1 窗口壳** | Tender 风格窗口、标签条、工具栏、omnibox、快捷键、贴靠/最大化动画、内部新标签页 | `--grab-window browserWindow` 暗/亮截图；快捷键用例；标签基础操作 |
| **M2 引擎功能** | 新窗口/弹窗、查找、缩放、HTML5 全屏/F11、DevTools、查看源码、右键菜单、权限、外部协议、PDF/打印、错误页 | 真站矩阵（§11.2）逐项结论；B 站全屏与弹幕复测 |
| **M3 路由与代理** | `RouteRules/RouteHandler/LocalStaticServer/ProxyConfig`、规则设置页、屏蔽页、本地站点、命中日志 | `--route-test`；本地站 MJS/WASM/MP4(206)；遍历 403；代理失败不直连；无规则零影响 |
| **M4 下载器** | 分段引擎、混合下载、下载页、锁/续传/自适应、`.part` 条子 | §9.6 全项；Flower 合同测试 C++ 版全绿；100MB+ 实机 sha256 |
| **M5 数据与诊断** | SQLite 各表、session 恢复、书签/历史 UI、清数据、诊断页、主题/强调色 | `ctest`；重启恢复；异常退出恢复；清数据验证 |
| **M6 默认浏览器与发布** | 能力注册、默认检测、设置深链、assoc-probe、单实例转发、Tender 任务栏验证、打包/安装脚本 | 默认浏览器全链路；外部链接点击；重启/更新后检查；Tender metro 任务栏/Alt+Tab 截图；干净目录启动 |

**开发/部署约定（沿用 Tender 工作方式）**：构建 `cmake --build --preset windows-msvc-release --target Breezer BreezerTests --parallel 8`；测试 `ctest --preset windows-msvc-release --output-on-failure`；绿后直接部署 `build/release/Release/Breezer.exe` → `dist/`（dist 需含 Qt 运行时；`tools/package.ps1` 负责 windeployqt + WebView2Loader.dll）；自动部署不等待用户点名。

**2026-12-24 范围裁决（用户）**：M1 简化为「标签条/工具栏/omnibox/收藏夹栏（带文件夹）；主菜单只做 缩放(- 100% + 全屏)/下载/设置；右键菜单只做 检查」；其余窗体壳与快捷键由实现自定。已落地并验证，细节与限制见 `docs/HANDOFF.md` §6。

**2026-12-25 进度**：M3 路由与代理、M4 分段下载引擎、M5 数据与诊断均已落地并验证（M5 含 history 表与历史页、书签管理页、omnibox 本地建议（独立非聚焦 tool 窗）、favicon 抓取、清浏览数据（SQLite + `ClearBrowsingData`）、`breezer://diagnostics`、20 色强调色/搜索引擎、站点权限管理、下载移除记录与完成 Toast、新标签页常用站点；39 tests 全绿）；实现、验证与限制见 `docs/HANDOFF.md` §8/§9/§10。**M6 默认浏览器与发布 + M5 余项已落地并验证**（HKCU 能力注册/默认检测/Settings 深链/`--assoc-probe`/`--register-assoc`/`--uninstall-cleanup`、单实例 QLocalServer 转发、AUMID 与多尺寸 DIB 图标、`tools/install.ps1`、关闭前确认+优雅暂停、Toast 队列+悬停暂停、favicon 落库、历史条数上限、sync 脚本保护 accent 段；42 tests 全绿）——见 `docs/HANDOFF.md` §11。**全部里程碑完成。**

## 13. 验证策略与 CLI

- 单元/合同测试（Qt Test）：URL 解析、omnibox 排序、route matcher、路径安全、MIME/Range 解析、下载 probe/landing/spans/lock/adaptive（假 HTTP 服务器用 `QTcpServer` 在测试内起四种形状）、session 序列化、store schema。
- 引擎集成探针：`--compat-probe`、`--probe`、`--route-test`、`--download-probe`、`--grab-window`、`--quit-after`；不依赖人工肉眼即可回归的项写成脚本（后续 `tools/smoke.ps1`）。
- 真站人工矩阵：§11.2，记录到 `docs/HANDOFF.md`（含 WebView2 版本/日期/截图路径）。
- 内存/残留：开 1/5/20 标签的 Private WS 记录；关闭窗口后 `msedgewebview2.exe` 残留检查（无）。
- 安全/副作用检查：退出后无自建监听端口（除下载/本地服务按需）、无系统代理修改、无 HKLM 写入、无全局钩子。
- CLI 选项总表：

| 选项 | 说明 |
|---|---|
| `--open-url <url>` / `--open <path>` | 打开 URL / 本地 HTML 或目录 |
| `--new-tab <url>` / `--new-window <url>` | 新标签 / 新窗口 |
| `--incognito` | 预留（v1 不实现） |
| `--probe <file>` | 输出标签/引擎/DPI/状态 JSON |
| `--compat-probe <file>` | 输出 codec/API/UA 能力 JSON |
| `--route-test <url>` | 输出命中规则与动作 JSON |
| `--download-probe <url> --download-out <dir> --download-probe-json <file>` | 无窗下载探针 |
| `--assoc-probe <file>` | 输出关联/默认浏览器状态 JSON（只读） |
| `--register-assoc` | 注册 HKCU 能力键并输出 JSON（用于验收/修复） |
| `--settings` | 打开设置页（转发到已有实例） |
| `--allow-multiple` | 跳过单实例检测（并行测试/多配置） |
| `--grab-window <objectName> --grab-file <png> [--grab-delay ms]` | 抓 QML 窗口 |
| `--quit-after <ms>` | 冒烟定时退出 |
| `--uninstall-cleanup` / `--purge` | 清理自建注册键 / 用户数据 |
| `--help` / `--version` | 帮助 / 版本 |

## 14. 风险与开放问题

| 风险 | 触发条件 / 证据 | 处理 |
|---|---|---|
| B 站仍不能播 | M0 G1 失败 | 停线重评 CEF（专有编解码构建）；更新 §4.2 |
| `WebResourceRequested` 被 SW/缓存绕过 | M0 G2 实测 | CDP `Fetch` 兜底或文档限制；设置页提示 |
| 自定义代理需重启 | WebView2 环境级参数 | 保存后提示重启；状态栏提示“下次启动生效” |
| 多流被 CDN 限流/不如单流 | Flower 实测（4 流反而慢） | 自适应减流 + 设置里可关分段；默认 4 流 |
| Cookie 重放失败（防盗链/一次性签名） | 实测 | 回退 WebView2 原生下载 |
| 默认浏览器哈希不可用 | Tender 哈希只覆盖 FileExts | 主路径 Settings 深链；`--assoc-probe` 验证后再决定加速路径 |
| Tender SnapAssist 不列第三方窗口 | M6 验证 | 仅记限制；需改 Tender 时先问用户 |
| WebView2 Runtime 版本碎片 | 企业机可能旧/缺 | 启动检查 + 引导安装；`--version` 报告 |
| DRM 站点不可用 | 实测为准 | 回退“用 Edge 打开”，不承诺 |
| 本地路由目录逃逸 / 本地服务被本机探测 | 安全设计 | 规范化+根校验+随机 token+仅回环；测试覆盖 |
| 内存/进程残留 | 多标签 | suspend + 关闭 controller + 退出断言 |

**开放问题（M0 前默认值，用户可改）**：搜索默认 Bing；下载默认 `%USERPROFILE%\Downloads`；分段默认 4 流、并发 3；`.html` 关联默认关；DevTools 默认开；标签拖出新窗口默认开。未指定则按此实现。

## 15. 参考

- Tender 视觉 token：`C:\Users\37549\Desktop\Vibe Coding\useful\Tender\qml\Expressive.qml`
- Tender 窗口/文件窗实现：`...\Tender\qml\FileWindow.qml`、`src\core\WindowTracker.h`
- Tender 单实例：`...\Tender\src\main.cpp`（`Tender.SingleInstance`）
- Tender 默认应用哈希：`...\Tender\third_party\UserChoiceLatestHash`、`src\core\MediaAssociation.cpp`
- 原型：`C:\Users\37549\Desktop\Vibe Coding\稀土\HViewer.pyw`
- 下载器参考：`C:\Users\37549\Desktop\Vibe Coding\useful\Flower\flower\{probe,landing,engine,net}.py`
- 路由参考：`C:\Users\37549\Desktop\Vibe Coding\useful\Online\Block\Block.pyw`、`blocked_page.html`
