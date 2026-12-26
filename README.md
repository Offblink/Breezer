# Breezer 🍃

> A light and fast browser like breeze —— Tender 的默认浏览器。

Breezer 是一个独立的 Windows 11 浏览器：页面由 **WebView2** 渲染，外壳与设置页沿用 **Tender** 的 Material 3 Expressive 视觉与交互，使用 C++20 + Qt 6.8.3（QML）+ Win32 实现。它不嵌入 Tender，也不依赖 Tender 运行时进程。

![Breezer 浏览页面](docs/shots/m1-01-web.png)

## 功能

- **标签与导航**：多标签、拖拽重排/拖出成新窗口、会话恢复、后台挂起（`TrySuspend`）、页内查找、按站点持久化缩放、HTML5 全屏与 F11、查看源代码、打印与内置 PDF、DevTools。
- **omnibox**：URL/本地路径/搜索解析、本地建议（历史 frecency / 书签 / 标签 / 最近关闭）、L2 搜索历史、L1 关键词站点搜索（`gh` / `bili` / `zh` / `yt` / `mdn` …）、L3 远程搜索建议（Bing / 百度 / Google / DuckDuckGo，可关闭）。
- **收藏夹**：嵌套文件夹（深度 ≤5）、左侧悬浮收藏夹栏（靠近左缘自动展开）、书签管理页、书签/文件夹编辑与移动。
- **数据与诊断**：历史页（按天分组、搜索、清理）、站点权限管理、清浏览数据、强调色 20 色、搜索引擎切换、favicon 缓存、`breezer://diagnostics` 自检页与报告复制。
- **下载**：移植 Flower 语义的分段续传下载引擎（多流、暂停/继续/取消/重试、`.part` 分片与条子、断点接管）、WebView2 原生回退（blob / data / 登录页 / 4xx）、下载页历史持久化、传输浮层与队列上移/置顶、任务栏进度、完成 Toast、关闭前确认。
- **路由与代理**：`routing.json` 规则（host / hostSuffix / keyword / glob / regex；block / localPage / localSite / redirect）、本地静态服务（`--open` / `Ctrl+O`）、Range 支持、命中日志、规则热重载、系统/直连/自定义 HTTP 代理。
- **密码与 Cookie**：DPAPI 加密密码库、同源自动填充、密码生成、Edge Login Data（v10）与 CSV 导入；Edge Cookie（v10）与 Netscape `cookies.txt` 导入。
- **网页文件选择器**：`<input type=file>`（含 `<label for>` 与手势内 `input.click()`）通过 **Tender Picker API**（`Tender.Picker.v1`）弹出 Tender 选择器，支持单选与多选回填 `File` 对象；Tender 不可用时回退内置选择器。
- **系统集成**：默认浏览器能力注册与 `ms-settings:defaultapps` 跳转、`.pdf` 处理程序注册（`Breezer.pdf` 写入 Capabilities / OpenWith，设置页提供「设为默认 PDF…」入口；Windows 11 的 UCPD 保护下默认程序仍需在系统设置确认）、单实例转发（`--open-url` / `--new-tab` / `--new-window`）、`--open` 打开本地文件（HTML / PDF 等）、AUMID 与多尺寸 ICO、`tools/install.ps1` 安装脚本、`--assoc-probe` / `--register-assoc` / `--uninstall-cleanup`。
- **窗口壳**：`qml/WindowShell.qml` 统一提供圆角无边框、8 向 resize、最大化/还原/贴靠 120ms 几何动画、Win+方向键原生贴靠、鼠标拖边贴靠后的「贴靠到另一侧」候选框（`SnapAssistWindow`，DWM 缩略图 + ↑↓/Enter/Esc）、打开/关闭/最小化/还原淡入淡出（平台层 `Window.opacity`，覆盖 WebView2 子窗口）；窗口在标题/几何/初始标签就绪后才显示。

![新标签页](docs/shots/m1-02-newtab.png)

## 构建与运行

需求：

- Windows 11 x64、Visual Studio 2022 Build Tools（MSVC）
- Qt 6.8.3 `msvc2022_64`
- WebView2 Runtime（系统通常自带）与 WebView2 SDK（NuGet `Microsoft.Web.WebView2`）
- CMake ≥ 3.21

```powershell
# WebView2 SDK 路径按本机位置覆盖（默认指向 ~/.nuget 缓存）
cmake --preset windows-msvc-release -DWEBVIEW2_ROOT="<path-to>/microsoft.web.webview2/1.0.3719.77/build/native"
cmake --build --preset windows-msvc-release --target Breezer BreezerTests --parallel 8

# 运行单元测试（需把 Qt bin 加进 PATH）
$env:PATH = "C:/Qt/6.8.3/msvc2022_64/bin;" + $env:PATH
build/release/Release/BreezerTests.exe -platform offscreen

# 打包到 dist/（windeployqt 收集 Qt 运行时）
powershell -ExecutionPolicy Bypass -File tools/package.ps1
```

启动：`dist/Breezer.exe`。配置与数据在 `%APPDATA%\Breezer\`（`browser.db`、`config.ini`、`routing.json`、`session.json`、`WebView2/`）；`--config-dir <dir>` 可隔离运行。

## 与 Tender 的关系

- Breezer 是独立项目与独立进程；与 Tender 的集成点是 **Tender Picker API**：Breezer 通过 `--tender-picker-ipc <name>`（默认 `Tender.Picker.v1`）调用 Tender 的文件/文件夹选择器，用于「另存到…」、导入 CSV/Cookie、打开本地文件、路由路径选择以及网页 `<input type=file>`。
- 协议文档见 Tender 仓库 `docs/PICKER-API.md`。

![设置页](docs/shots/m1-03-settings.png)

## 文档

- 设计规格：[docs/SPEC.md](docs/SPEC.md)
- 视觉与交互：[docs/UIUX.md](docs/UIUX.md)
- 里程碑实现与验证记录：[docs/HANDOFF.md](docs/HANDOFF.md)

## 参考项目

| 项目 | 用途 |
|---|---|
| [Block](https://github.com/Offblink/Block) | 本地 HTTP/HTTPS 代理与网站屏蔽工具：路由 `block` 动作、屏蔽提示页与代理解析的参考；Breezer 只做浏览器内路由，不迁移系统级代理 |
| [Flower](https://github.com/Offblink/Flower) | 多流分段续传下载器：`probe` / `landing` / `engine` 语义、`.part` 条子与断点续传；Breezer 下载引擎为其 C++ 移植 |

## 许可

[MIT](LICENSE)
