# Breezer UI/UX 规范（UIUX.md）

- 日期：2026-12-24
- 状态：v0.1，与 `docs/SPEC.md` 配套；数值冲突时以 Tender 的 `qml/Expressive.qml` 为源并回改本文
- 设计来源：Tender（`C:\Users\37549\Desktop\Vibe Coding\useful\Tender`）的 M3 Expressive 体系
  - Token：`qml/Expressive.qml`（复制到本项目 `qml/Expressive.qml`）
  - 窗口参照：`qml/FileWindow.qml`（无边框、圆角、标题栏 44、按钮 36×32、120ms 几何动画）
  - 组件参照：`qml/components/`（`InputField` / `ListRow` / `Dialog` / `Toggle` / `ScrollBar` / `PageHeader` / `SearchBox` / `Button` / `ProgressBar` / `TenderGlyph` / `WindowSnapDrag`）
- 原则：**浏览器长得像 Tender 的一个内置窗口，而不是"装了 Tender 皮肤的 Chrome"**

---

## 1. 设计原则

1. **一套 token，零字面值**：所有颜色、圆角、字号、动效时长只从 `Expressive.*` 与 `App.*` 取；页面不得出现 `#xxxxxx`、`radius: 12` 之类硬编码（组件内部实现引用 token）。
2. **chrome 安静**：标签条与工具栏只保留必要信息；无下载时无底部条、无书签时无书签栏、无查找时无查找条——隐藏即**不占布局**（内容区随之上移）。
3. **两套浮层规则（airspace）**：
   - 进布局：书签栏、查找条、下载提示条、Google 登录提示条 → 改变 WebView2 `Bounds`，不叠 QML。
   - 独立窗口：omnibox 下拉、右键菜单、标签悬停预览、权限框、Toast → 独立无边框 tool 窗口（与 Tender `TrayMenu` / `Flyout` / `FileMenu` 同范式）。
   - 内部 QML 页：隐藏 WebView2 内容窗后整页显示。
4. **状态可见**：加载、载入失败、被路由屏蔽、代理不可达、下载进行/暂停/失败、权限等待都有明确且可操作的界面，不静默。
5. **动效克制**：只用 M3 Expressive 弹簧与淡入；`motion.reduced` 时全部收敛为瞬时（1ms）。不缩放网页内容、不给内容区做转场。
6. **键盘优先**：所有 chrome 功能可键盘到达；Esc 按固定优先级收敛（见 §6.2）。

---

## 2. Token（来源 `Tender/qml/Expressive.qml`）

### 2.1 色彩角色（暗 / 亮）

| 角色 | 暗色 | 亮色 | 用途 |
|---|---|---|---|
| `surface` | `#141218` | `#FEF7FF` | 窗口底、内部页底 |
| `surfaceContainerLowest` | `#0F0D13` | `#FFFFFF` | 弹层/输入底（极少） |
| `surfaceContainerLow` | `#1D1B20` | `#F7F2FA` | 卡片、分组 |
| `surfaceContainer` | `#211F26` | `#F3EDF7` | 标签条/工具栏底 |
| `surfaceContainerHigh` | `#2B2930` | `#ECE6F0` | 悬浮菜单、激活标签、提示条 |
| `surfaceContainerHighest` | `#36343B` | `#E6E0E9` | 输入 hover、选中底 |
| `content` | `#E6E0E9` | `#1D1B20` | 主文字、图标 |
| `contentVariant` | `#CAC4D0` | `#49454F` | 次要文字、未激活标签、说明 |
| `outline` | `#938F99` | `#79747E` | 强分隔/边框 |
| `outlineVariant` | `#49454F` | `#CAC4D0` | 1px 分隔线 |
| `primary` | `#D0BCFF` | `#6750A4` | 焦点环、激活指示、链接、主操作 |
| `contentPrimary` | `#381E72` | `#FFFFFF` | primary 上的文字 |
| `primaryContainer` | `#4F378B` | `#EADDFF` | 选中行底、主按钮底 |
| `contentPrimaryContainer` | `#EADDFF` | `#21005D` | 上者文字 |
| `secondaryContainer` | `#4A4458` | `#E8DEF8` | 保留 M3 角色（当前 UI 未使用；中性 chip 用 `surfaceContainerHigh`） |
| `contentSecondaryContainer` | `#E8DEF8` | `#1D192B` | 上者文字 |
| `tertiaryContainer` | `#633B48` | `#FFD8E4` | 保留 M3 角色（当前 UI 未使用） |
| `error` | `#F2B8B5` | `#B3261E` | 关闭 hover、失败、无查找结果 |
| `contentError` | `#601410` | `#FFFFFF` | 上者文字 |

- **强调色**：`App.accentColor` 取 20 色表之一（`Accent` 名称：amber/brown/cobalt/crimson/cyan/emerald/green/indigo/lime/magenta/mauve/olive/orange/pink/purple/red/sienna/steel/teal/violet），默认 `cobalt`（保持上表 M3 固定值）。其余 19 色为派生角色：
  - `accentColor` = 色表原值（设置页圆点显示原色）；
  - `primary` = 保色相调过的可用色：浅色压暗、暗色提亮（已够亮则不变），保证对 `surfaceContainerHigh` 的 WCAG 对比度 ≥ 3:1；
  - `contentPrimary` = `accentForeground` = 对 `primary` 分别计算 `#1D1B20` / `#FFFFFF` 的真实对比度并取高者；
  - `primaryContainer` / `contentPrimaryContainer` = 固定亮度带 tonal 容器（暗：L 0.28 / 0.88；亮：L 0.90 / 0.22），色相跟随强调色，对比度 ≥ 4.5:1。
  - 用途：焦点环、激活标签指示条/加载线、进度条、选中项、开关、勾选、主按钮、文本选中。
- **语义色限制**：不另造 success/warning 色板。状态只用：`primary`（成功/通过）、`error`（失败/危险）、`contentVariant`（中性/警告说明）、`surfaceContainerHigh`（中性标签/chip）。诊断页 ✓ 用 `primary`，✗ 用 `error`。
- **玻璃/遮罩**（仅弹层/Toast 边框使用，不用作网页背景模糊）：
  - `glassBorder`：暗 `#2EFFFFFF` / 亮 `#24000000`（1px 边框）
  - `glassHairline`：暗 `#40FFFFFF` / 亮 `#B3FFFFFF`（顶部高光，仅菜单/Toast，可选）
  - `scrim`：暗 `#8C000000` / 亮 `#66000000`（权限框/对话框遮罩，独立窗口内）
  - `glassRegularBg`：暗 `#B3211F26` / 亮 `#CCFEF7FF`（若启用半透明窗体；默认用不透明 `surfaceContainer`，避免与 WebView2 叠层视觉干扰）
  - 不用 `glassBlur` 盖网页。
- **hover/press 叠色**：`hover` 暗 `#14FFFFFF` / 亮 `#14000000`；`press` 暗 `#22FFFFFF` / 亮 `#22000000`（或 `withAlpha(content, 0.10 / 0.16)`）。

### 2.2 形状

| Token | 值 | 用途 |
|---|---|---|
| `shapeXs` | 4 | 徽标角 |
| `shapeSm` | 8 | 小标签、书签项 |
| `shapeMd` | 12 | 标签页、菜单项 hover 底、搜索建议行 |
| `shapeLg` | 16 | 输入框、按钮、菜单窗、Toast、卡片 |
| `shapeLgInc` | 20 | 大卡片、分组 |
| `shapeXl` | 28 | **浏览器主窗口圆角**（最大化/贴靠时 0） |
| `shapeXlInc` | 32 | 大弹层（权限框可用 28 即可） |
| `shapeFull` | 9999 | 圆形按钮（窗体控制/导航按钮可选） |

### 2.3 动效

| Token | 值 | 用途 |
|---|---|---|
| `motionExpressiveFastEffects` | 150ms | hover/press、颜色、淡入 |
| `motionExpressiveDefaultEffects` | 200ms | 菜单/下拉出现、内部页淡入 |
| `motionExpressiveSlowEffects` | 300ms | 页面切换、Toast 退场 |
| `motionExpressiveFastSpatial` | 350ms | 标签新增/移除、面板展开 |
| `motionExpressiveDefaultSpatial` | 500ms | 较大布局移动（V1 少用） |
| `motionExpressiveSlowSpatial` | 650ms | 少用（V1 不用） |
| `springOvershoot` | 1.12 | OutBack 过冲（标签让位、卡片入场） |
| `curveMain` | `[0.2, 0, 0, 1]` | 标准/几何 |
| `curveOut` | `[0, 0, 0.2, 1]` | 进入 |
| `curveIn` | `[0.4, 0, 1, 1]` | 退出 |
| 窗口几何动画 | **120ms** `curveMain` | 最大化/还原/贴靠，沿用 FileWindow；可中断；`reducedMotion` → 1ms |
| 窗口开合（可选） | 280ms opacity + scale 0.97→1 | 新窗口打开（FileWindow `openDuration` 同款） |

- `App.reducedMotion == true` 时：所有 `Behavior`/`NumberAnimation` 时长 1ms，不做过冲与位移。

### 2.4 字体与字阶

- 字体：`Segoe UI`；中文回退系统字体；代码/源码/诊断值：`Consolas`（仅这两处）。
- 不引入第三方字体。

| 名称 | 字号/行高/字重 | 用途 |
|---|---|---|
| `display` 57/64 w400 | 新标签页大标题（少用） |
| `headline` 32/40 w400 | 内部页主标题 |
| `title` 28/36 w400 | 空状态标题（error/blocked 页内 HTML 同值） |
| `subtitle` 22/28 w500 | 分区大标题 |
| `titleMedium` 16/24 w500 | 卡片标题、Dialog 标题 |
| `body` 16/24 w400 | 正文、历史标题 |
| `bodyMedium` 14/20 w400 | 默认 UI 文字、菜单项、地址栏输入 |
| `labelLarge` 14/20 w500 | 按钮、标签条标题 |
| `caption` 12/16 w500 | 副标题、URL、状态、快捷键提示 |
| `labelMedium` 12/16 w500 | 徽标、小按钮 |

### 2.5 网格与间距

- 4px 基准；常用间距 4 / 8 / 12 / 16 / 20 / 24 / 32。
- 页边距：内部 QML 页 32（窄窗 < 900 时 24）；工具栏左右 12；标签条左右 8。
- Tender grid（`unit 20 / gutter 12 / margin 24`）只用于新标签页 top sites 网格（`tile 120`、`tileWide 252`）。

---

## 3. 窗口版式

### 3.1 普通窗口（默认 1280×820，最小 760×480）

```
╭────────────────────────────────────────────────────────────────────────────╮  圆角 28（shapeXl）
│ ▸[ Tender · 新标签页        × ] [ 文档 — 标签   × ] [ ＋ ]        ─   □   ✕ │  44  tabStrip
├────────────────────────────────────────────────────────────────────────────┤
│  ←   →   ↻   ⌂  │ [ 🔒 https://example.com/                        ] ☆ ⤓ ⋯ │  52  toolbar
├────────────────────────────────────────────────────────────────────────────┤
│  ▸ 文档   ▸ 工具   ▸ 论文                                          ⌄        │  34  bookmarkBar（可选）
├────────────────────────────────────────────────────────────────────────────┤
│                                                                            │
│                     WebView2 内容区（原生子 HWND）                          │  content
│                     bounds = 整窗 − 上方各行高度                            │
│                                                                            │
╰────────────────────────────────────────────────────────────────────────────╯
```

| 区域 | 高度 | 说明 |
|---|---|---|
| 窗口边框 | 1px | `glassBorder`；DWM 阴影；最大化/贴靠时圆角 0、边框可留 |
| 标签条 `tabStrip` | 44 | 上边距 4；标签 36 高；右侧窗口控制 36×32（间距 2，右边距 8）；空白处可拖窗/双击最大化 |
| 工具栏 `toolbar` | 52 | 左 padding 12；导航按钮 40×40（间距 4）；分隔 1px `outlineVariant`（高 24，左右 6）；omnibox 40 高，`flex`；右侧动作 40×40（间距 2，右 padding 8） |
| 书签栏 `bookmarkBar` | 34 | 显示条件：`browser.bookmarksBar && 书签数>0`；隐藏时不占高度 |
| 查找条 `findBar` | 44 | 布局内，出现在工具栏下方（书签栏之上或下方固定：**工具栏正下方**），占高度 |
| 登录/信息条 `infoBar` | 44 | 布局内：Google 登录提示、下载提示（同时最多 1 条，优先级：权限/登录 > 下载） |
| 下载提示条 `downloadsBar` | 44 | 可选：有新下载进行中时显示“N 个下载进行中 · 查看”，可关闭；不阻塞内容 |
| 内容区 | 余量 | WebView2 填满；不叠加任何 QML；加载进度为工具栏底部 2px 线 |

- **窗口控制按钮**：36×32，`shapeFull`；hover 10% content 底；关闭 hover `error` 底 + `contentError` 字；glyph 用 `Segoe MDL2 Assets`（或 TenderGlyph 对应矢量）：最小化 `E921`，最大化 `E922`，还原 `E923`，关闭 `E8BB`（若 MDL2 名称不确定，用 FileWindow 现有 `— □ ✕` 文本样式保持一致，最终以 FileWindow 为准）。
- **全屏**：F11 = 隐藏标签条/工具栏/书签栏，内容区填满；页面 HTML5 全屏 = 整窗进可用区并隐藏全部 chrome；Esc 退出。

### 3.2 整体视觉层次

- 标签条/工具栏底用 `surfaceContainer`，窗口/内部页底 `surface`，内容区由网页自定。
- 不使用渐变、强阴影、彩色标题栏；hover 只做 10% 叠色；选中/激活只做 `primaryContainer` 或 `primary` 指示条。
- chrome 与内容区之间 1px `outlineVariant` 分隔（工具栏下沿）；最大化时保留。

---

## 4. 组件规格

### 4.1 标签条与标签（`TabStrip` / `TabItem`）

```
┌───────────────┐┌───────────────┐
│ ● Tender · … ×││   文档 — …  × │  ＋
└───────────────┘└───────────────┘
━━━━━━━━━━━━━━━━
 5px accent 指示条（仅激活标签底）
```

| 属性 | 规格 |
|---|---|
| 标签尺寸 | 高 36；默认宽 168；范围 96–220；整条可滚动（收缩到 96 后横向滚轮/溢出箭头） |
| 形状 | 圆角 `shapeMd`（12）；底边与工具栏相接；激活标签底 `surfaceContainerHigh`，底边 5px `App.accentColor` 圆角指示条（左右缩进 8） |
| 未激活 | 透明底，文字 `contentVariant`；hover 10% content；press 16% |
| 激活 | 文字 `content`，`labelLarge`（14/20 w500）；底 `surfaceContainerHigh` |
- favicon | 16×16；加载中替换为 16px 旋转小环（`ProgressRing5` 简化/2px 弧，`primary`）；失败回退 16×16 圆角方块（`shapeXs`）+ 域名首字母，底色 `surfaceContainerHigh`、字色 `contentVariant`（中性，不随强调色） |
| 标题 | 单行 `ElideRight`；最多显示到宽度 − padding；`tooltip` = 完整标题 + 域名（独立窗口，500ms 后出现） |
| 关闭按钮 | 24×24 `shapeFull`，默认隐藏（宽 < 120 或激活/悬停时显示）；hover 10% content，press 16%；图标 `E8BB` |
| 新建按钮 | 36×36，`shapeMd`；hover 10%；图标 `E710`；始终在标签之后（随内容滚动或固定右侧，v1 固定右侧） |
| 加载指示 | 标签底部 2px `primary` 不确定进度线（仅加载中标签，避免全局跳动）；同时工具栏底部 2px 进度线仅激活标签显示 |
| 拖拽重排 | drag 时标签 `opacity 0.6` + scale 0.98；被让位标签 160ms `OutBack` overshoot 1.04 位移（`ListModel.move` + `displaced`）；松手落位 |
| 拖出 | 拖出标签条下沿 > 40px 或松手在窗外 → 新窗口（256×180 半透明缩略预览可选，v1 可用 40×28 标签截图）；`window.tabs.dragOut=false` 关闭 |
| 中键 | 关闭 |
| 滚轮 | 在标签条上滚动 → 切换上一个/下一个 |
| 右键 | 独立菜单：刷新 / 复制链接 / 关闭 / 关闭其他标签 / 关闭右侧标签 |
| 溢出 | 收缩优先于滚动；滚动时标签条两端出现 24px 渐隐/箭头（不遮文字过多） |

### 4.2 工具栏（`Toolbar`）

| 控件 | 规格 |
|---|---|
| 容器 | 高 52；背景 `surfaceContainer`；左 12 / 右 8 padding；底部 1px `outlineVariant` |
| 导航按钮 | 40×40 `shapeLg`（16）；图标 18px（`E72B` 后退、`E72A` 前进、`E72C` 刷新/加载中变 `E711` 停止、`E80F` 主页）；默认 `contentVariant`；disabled 30% 透明；hover 10% content；press 16%；tooltip 带快捷键 |
| 分隔线 | 1×24 `outlineVariant`，左右 margin 6 |
| 地址栏 `omnibox` | 高 40，`shapeLg`（16），底 `surfaceContainerHigh`（hover `surfaceContainerHighest`）；左 icon 16（`E72E` 锁 = https；`E774` 地球 = http/未知；`E7BA` 警告 = 不安全）；文字 `bodyMedium` 14，`content`，`ElideMiddle`（未聚焦时省略 scheme）；右内嵌 星标 `E734`/`E735`（收藏/已收藏）28×28 hover 底 |
| 聚焦态 | 1.5px `App.accentColor` 边框（同 `InputField`），底 `surfaceContainerHighest`，全选文本；出现 omnibox 下拉（独立窗口，见 §4.3） |
| 不安全提示 | http 站点：地球 + “不安全”文字 `caption` `error`；点击弹出安全信息小面板（独立菜单：连接信息 / 用 Edge 打开）。不阻断访问 |
| 右侧按钮 | 40×40 `shapeLg`：下载 `E896`（有进行中下载时图标底角 8px `primary` 点）、菜单 `E712`（主菜单：新标签/新窗口/历史/书签/下载/缩放/打印/用 Edge 打开/设置/关于） |
| 缩放徽标 | 缩放变化后地址栏右内侧浮出 `125%`（`secondaryContainer`、`caption`），1.5s 后淡出；不占布局 |
| 加载进度 | 工具栏底边 2px：激活标签加载中时显示，不确定段宽 38% 以 2.6s 滑动（Tender ProgressBar 同款）；完成淡出 150ms；不移动内容 |

图钉/扩展按钮不出现（无扩展）；个人资料头像不出现（默认单一 profile，设置页显示“清除浏览数据”）。

### 4.3 Omnibox 下拉（独立无边框窗口 `OmniboxPopup`）

- 位置：紧贴地址栏下方 6px，左对齐地址栏；宽 = max(地址栏宽, 420)，最大 640；最大高 420，超滚动。
- 外观：`surfaceContainer`；圆角 `shapeLg`（16）；1px `glassBorder`；阴影用 DWM 或 Tender 弹窗同款；无遮罩。
- 行高 40；左右 padding 12；图标 16 + 主文字 `bodyMedium` + 次文字 `caption`（`contentVariant`，右侧或下方）；hover/选中：选中行 `primaryContainer` + `contentPrimaryContainer`（键盘），hover 10% content。
- 结构（有输入时）：
  1. 首行：“搜索/访问” 提示（`E721` 或 `E774` + 输入内容截断 + 右 hint “搜索 / 打开”）
  2. 标签页（若标题/URL 匹配，最多 3）
  3. 书签（最多 2）
  4. 历史（最多 5，按 frecency）
  5. 底栏（高 28，`caption` `contentVariant`）：`↑↓ 选择 · Enter 打开 · Alt+Enter 新标签 · Tab 补全`
- 空输入：最近关闭（最多 3）+ 历史前 6；无历史时隐藏弹出。
- 键盘：↑↓ 循环；Enter 打开当前（默认首行）；Alt+Enter 新标签；Tab 把当前建议填入地址栏并保持焦点；Esc 关闭并把焦点还给页面（不改变导航）。
- 输入 150ms 防抖刷新建议；关闭条件：失焦、Esc、Enter、点击外部。

### 4.4 书签栏 / 左侧收藏夹栏（`BookmarkBar`）

- 现行实现（2026-12-26 第二轮后）：**靠左的独立浮层 Tool 窗口**（不占布局高度/宽度），默认隐藏；鼠标靠近窗口左边缘（QML 左缘热区或 WebView2 页面左缘探针上报的 `contentEdgeHover`，最大化时也能触发）滑出，宽 220、圆角 `shapeLg`、底 `surfaceContainerHigh`、1px `glassBorder`；移开后 380ms 收起（`folderMenu` 打开期间保持）。
- 书签项：竖排、高 32、`shapeMd`；左 10 图标（文件夹 `E8B7` / 书签 `E7C3`，favicon 留后续）+ 8 间距 + 文字 13px `content` elide；hover `hover` 底；点击文件夹在其右侧弹出多列收藏夹树（点击逐层展开）；点击书签 `newTab(url)` 新标签页打开。
- 空状态：不显示（书签/文件夹数为 0 时整条隐藏）；设置页「显示收藏夹栏」开关控制是否可用。

### 4.5 查找条（`FindBar`）

- 位置：布局内、工具栏正下方（书签栏之上）；高 44；底 `surfaceContainer`；下沿 1px `outlineVariant`；出现/消失 150ms 淡入 + 上移 6px；出现时内容区 bounds 同步下移（不做动画）。
- 结构：左 12 → 输入框（高 32、宽 280、`shapeSm`、底 `surfaceContainerHigh`，聚焦 1.5px accent）；匹配计数 `3/12`（`caption`，`contentVariant`，无结果用 `error`）；上一个 `E70E` / 下一个 `E70D`（32×32 `shapeMd`）；关闭 `E8BB`（32×32）。
- 行为：输入 150ms 防抖；`Enter` 下一个、`Shift+Enter` 上一个；无结果输入框下沿 2px `error`；`Esc` 关闭并还焦点给页面；关闭后清除高亮；切换标签时自动关闭。

### 4.6 右键菜单（独立窗口 `ContextMenuWindow`）

- 宽 236–320（按最长项）；行高 34；上下 padding 6；圆角 `shapeLg`（16）；底 `surfaceContainerHigh`；1px `glassBorder`；无标题；可滚动（> 屏高 70%）。
- 行：左 16 图标位（16px，`contentVariant`）+ 文字 `bodyMedium` + 右侧快捷键 `caption` `contentVariant`；hover `primaryContainer`? 用 10% content（与 Tender FileMenu 一致），按下 16%；禁用 38%。
- 分组分隔：1px `outlineVariant`，上下 margin 4。
- 动画：120ms opacity 0→1 + scale 0.98→1（origin 对齐指针角）；关闭瞬间。
- 键盘：↑↓、Enter、→ 子菜单、Esc 关闭；打开首项可聚焦但不 hover 高亮闪烁。
- 条目（按上下文）：
  - 链接：在新标签页中打开 / 在新窗口中打开 / 复制链接地址 / 复制链接文字
  - 图片：在新标签页中打开图片 / 图片另存为… / 复制图片地址
  - 选区：剪切 / 复制 / 粘贴 / 全选
  - 页面：后退 / 前进 / 刷新 / 打印… / 查看网页源代码 / 检查（受 `browser.devTools`）
  - 页面-通用底部：用 Edge 打开此页

### 4.7 权限对话框（独立窗口 `PermissionDialog`）

- 420 宽；圆角 `shapeXl`（28）；底 `surfaceContainer`；1px `glassBorder`；窗口内全屏遮罩 `scrim`（若为独立模态）；内容 padding 24。
- 结构：
  - 顶部：16px 图标（摄像头/麦克风/定位/通知等）+ 标题 `titleMedium`：`允许 example.com 使用摄像头？`
  - 来源行：`shapeSm` chip：地球图标 + `example.com`（`caption`，`contentVariant`，底 `surfaceContainerHigh`）
  - 说明 `bodyMedium` `contentVariant`：用途一句话（“该站点将可以访问你的摄像头画面。”）
  - 按钮行右对齐：`阻止`（文字按钮）`仅此一次`（描边/次级）`始终允许`（`primaryContainer`）
- 交互：Esc = 阻止；Enter = 焦点按钮（默认“仅此一次”）；关闭 = 阻止；焦点陷阱；同一标签连续请求不叠多个。
- 若同一 origin 已有持久决策：不再弹窗（设置页权限列表可改）。
- 危险权限（摄像头/麦克风/屏幕共享）加一句“可在设置 → 权限中撤销”。

### 4.8 内部 QML 页（新标签 / 设置 / 历史 / 书签 / 下载 / 路由 / 诊断 / 源码）

**通用骨架**：

```
┌──────────────────────────────────────────────────────────┐
│ [glyph] 页面标题（headline 32/40）            [操作按钮]  │  PageHeader（高 ~96，左右 32）
│ 副标题/说明（bodyMedium contentVariant）                  │
├──────────────────────────────────────────────────────────┤
│  内容区（滚动，自定义 ScrollBar：细、无贯穿轨道）          │
│  最大内容宽 880（居中），窄窗自动单列                      │
└──────────────────────────────────────────────────────────┘
```

- 背景 `surface`；卡片/分组底 `surfaceContainerLow`、圆角 `shapeLgInc`（20）、1px `outlineVariant`；不使用阴影。
- 设置行：左 label `body`（16）+ 说明 `caption` `contentVariant`；右控件（Toggle 44×24 / InputField / Button）；行最小高 56；分隔 1px `outlineVariant`；hover 不改底（设置行非整行可点，除 checkbox 行）。
- 内部页导航：在 PageHeader 下方一行文字 chips（`设置 · 历史 · 书签 · 下载 · 路由 · 诊断`），当前 chip `primaryContainer` 底 + `contentPrimaryContainer` 字；高 36；左右 32。窄窗（< 760）可横滚；新标签页不显示该 nav。
- 空状态：居中，图标 40（`contentVariant` 30% 透明）+ 标题 `title`（28）+ 说明 `bodyMedium` `contentVariant` +（可选）主按钮；无灰底边框。
- 点击行/列表项 hover 10% content；选中 12% accent 底；键盘焦点 1.5px accent 内描边（`shapeSm`）。
- 页面滚动条用 Tender `ScrollBar`（细，不画贯穿全高轨道）；网页内容滚动条保持 WebView2 默认。

**新标签页 `NewTabPage`**（不显示内部页 nav；无 WebView2 内容）：

- 背景 `surface`；垂直居中偏上（上方留 15% 高）。
- 顶部：大号标题 “Breezer”（64px DemiBold，无图标）+ 副标题 “输入网址或搜索” `caption` `contentVariant`。
- 中央：大搜索框（宽 min(640, 窗宽-128)，高 52，`shapeLg` 16，底 `surfaceContainerHigh`，聚焦 1.5px accent）；输入与工具栏 omnibox 同步焦点/文本/建议（点击大框即聚焦工具栏 omnibox 并弹出下拉；大框仅做视觉入口，避免双输入状态）——v1 实现为：大框获得焦点 → 焦点转给工具栏 omnibox。
- 下方：常用站点（历史前 6，4×2 或 6×1 网格；tile 120×96，`shapeLgInc` 20，`surfaceContainerLow`；图标 32 + 名称 `caption`；hover 10% content；点击打开；空历史时显示 4 个固定入口：设置/历史/书签/下载）。
- 底部小字：`breezer://settings` 链接 `caption` `contentVariant`（hover accent）；无新闻流、无广告、无每日图片。

**设置页 `SettingsPage`**：

- 顶部：PageHeader “设置”；无搜索（v1）。
- 分组（卡片）：
  1. **外观**：主题（分段：跟随系统 / 浅色 / 深色）、强调色（20 色圆点 24×24，选中外圈 2px `content`；色名 tooltip）、减少动效 Toggle、显示书签栏 Toggle。
  2. **浏览器**：主页 InputField、搜索引擎（分段/下拉）、启动恢复会话 Toggle、允许开发者工具 Toggle、标签拖出新窗口 Toggle。
  3. **下载**：下载目录（只读路径 + “更改…”按钮）、单任务流数（1–16 数字/步进，默认 4）、并发下载（1–8，默认 3）、关闭时确认进行中下载 Toggle、分段下载总开关 Toggle。
  4. **路由与代理**：入口行 → 跳 `breezer://routing`（或直接内嵌同页组件）。
  5. **默认浏览器**：状态行（“当前默认浏览器：是/否” + 绿/灰语义用 primary/contentVariant）、按钮「设为默认浏览器」、说明“将打开 Windows 设置”；`.html/.htm` 关联 Toggle（默认关）。
  6. **数据**：清除浏览数据…（对话框勾选：历史/缓存/Cookie/下载记录；确认）；恢复上次会话开关已在上方。
  7. **关于**：版本、WebView2 版本、Qt 版本、开源/致谢、`检查更新`（v1 可无网络，仅显示版本）、打开配置目录。
- Toggle 规格（共享组件 `qml/ToggleSwitch.qml`）：44×24，`shapeFull`，轨道 off `surfaceContainerHighest` + 1px `outline`，on `primary`；滑块 18 圆 off `contentVariant` / on `contentPrimary`；hover/press 叠 `hover`/`press` 且滑块 1.06 / 1.10 弹性缩放；Tab 聚焦显示外圈 2px `primary` 焦点环，Space/Enter 切换；滑块位移 150ms `OutCubic`。
- InputField：沿用 Tender 高 48（设置页可用 44 紧凑变体）、`shapeLg` 16。

**历史页 `HistoryPage`**：

- 顶部：PageHeader “历史” + 右侧“清空历史”（危险，二次确认 Dialog）。
- 工具栏行：SearchBox（高 40）过滤；右侧按日期提示。
- 列表：按天分组（今天 / 昨天 / 更早日期，分组标题 `labelLarge` `contentVariant`，吸顶淡底）；行高 56：favicon 20、标题 `body`（16）单行 elide、主机 `caption` `contentVariant`、右侧时间 `caption`；hover 10%；行尾删除按钮（悬停出现）`E74D`；点击打开（当前标签）、中键新标签。
- 空态：“还没有历史记录”。

**书签页 `BookmarksPage`**：

- 顶部：PageHeader “书签” + 右侧“添加书签”。
- 搜索框 + 列表：行高 56，favicon 20 + 标题 `body` + URL `caption` `contentVariant`；行尾编辑 `E70F` / 删除 `E74D`（hover 出现）；点击打开；拖拽排序 v1 不做（用位置编辑更简单 → v1 只支持按创建时间，设置页可排序“最新在前/标题”）。
- 编辑对话框（Tender `Dialog`）：标题 InputField、URL InputField、“显示在书签栏” Toggle、保存/取消；URL 校验。

**下载页 `DownloadsPage`**：

- 顶部：PageHeader “下载” + 右侧操作：“打开文件夹” / “清除已完成”。
- 进行中区（有任务时）：标题 `labelLarge` “进行中”；行高 72：文件字形 32（`FileGlyph` 或通用 `E896`）→ 名称 `body`（16）elide + 来源 host `caption`；第二行进度条（高 4、`shapeFull`、`primary`，底 `surfaceContainerHighest`）+ `6.25 MB / 16.00 MB · 2.98 MB/s · 约剩 3 秒`（`caption`）；行尾按钮 32×32：暂停 `E769` / 继续 `E768`、取消 `E711`（danger hover）；状态“正在连接/探测中”时显示不确定进度条。
- 暂停态：进度条 `outline`、按钮变继续；文案“已暂停 · 已保存 6.55 MB（可续传）”；取消确认（“将删除已下载的部分”）。
- 失败态：错误文案 `error` + “重试”按钮；保留已下 part 时可续传。
- 历史区：标题 “最近”；行高 56：名称 + 大小 + 时间；操作：打开文件 / 打开所在文件夹 / 重试 / 移除记录（不删文件）；已完成用 `primary` 小勾；取消/失败用 `contentVariant`/`error`。
- 空态：“没有下载任务”。

**路由页 `RoutingPage`**：

- 顶部：PageHeader “路由与代理” + “新建规则”主按钮。
- 规则列表（卡片分组）：每行高 64：启用 Toggle 开关；主行 `host: example.com`（`body`）+ 徽标（作用域 `document/subresource/all` 用 `surfaceContainerHigh` chip，动作 `本地站点/屏蔽/本地页/重定向` 用 `primaryContainer` chip）；次行目标路径/URL（`caption` `contentVariant`）；行尾上移 `E74A`/下移 `E74B`、编辑 `E70F`、删除 `E74D`（hover 显示，触控/键盘可达）。
- 规则编辑器（Dialog，宽 520）：匹配类型下拉（主机/主机后缀/关键字/Glob/正则）、模式 InputField、作用域分段（主文档/子资源/全部）、动作分段（本地站点/本地页面/屏蔽/重定向）、目标（路径 InputField + “选择目录/文件…” 按钮；屏蔽时隐藏）、说明文字（各动作一句话）；保存校验（正则语法、目录存在、路径在允许范围）。
- 测试条：InputField placeholder “输入 URL 测试命中规则” + “测试”按钮；结果显示命中规则名/动作/目标或“未命中任何规则”。
- 命中日志（可折叠）：最近 100 条，行高 36：时间、主机、规则、动作；清空按钮；空态说明。
- 代理区（卡片）：分段（跟随系统 / 直连 / 自定义）；自定义时显示 host、port、绕过列表 InputField；保存后提示“重启 Breezer 生效”（Dialog 或 infoBar）；说明：“下载与页面共用此代理；代理不可达不会自动改直连”。

**诊断页 `DiagnosticsPage`**：

- 顶部：PageHeader “诊断” + “复制报告”按钮 + “刷新”按钮。
- 信息卡片：浏览器版本、WebView2 Runtime 版本、Qt 版本、配置目录路径、当前 UA；每行 label `caption` `contentVariant` + 值 `bodyMedium`（Monospace 仅版本/UA）。
- 兼容能力卡片：两列清单（编解码：AVC/AAC/VP9/Opus/AV1；API：MSE / WebGL2 / WebGPU / WASM / WebRTC / SW / WebAuthn / IndexedDB；每项 ✓ `primary` / ✗ `error` + 备注）。“运行自检”按钮重新执行并更新。
- 站点提示：若 `msAvc=false` 等，顶部 `error` 说明条“当前引擎缺少 H.264/AAC，B 站等站点无法播放”。
- 不显示原始 JSON（可复制到剪贴板）。

**源码页 `ViewSourcePage`**：

- 顶部：PageHeader “网页源代码” + 副标题 URL + “全选/复制”按钮。
- 正文：`Consolas` 12/18 `content`，行号列 `contentVariant` 右对齐，底 `surfaceContainerLowest`，滚动；只读 `TextEdit` / 虚拟化文本（大文档截断到 2MB 并提示）。

### 4.9 屏蔽页 / 错误页 / 登录提示（WebView2 内本地 HTML）

由 `RouteHandler` 返回或导航到内部错误路由；**必须**使用与 QML 同一套 token 值（内嵌 CSS 变量，不依赖外部资源、无脚本联网）：

```
┌──────────────────────────────────────────────────┐
│                                                  │
│              [图标 48]  Tender 风格               │
│         已被路由规则阻止 / 无法访问此网站          │  title 28/36
│                                                  │
│       [🌐 example.com]  规则：r-blocked           │  shapeSm chip
│       说明文字（bodyMedium contentVariant）        │
│                                                  │
│     [ 返回 ]   [ 编辑规则 ] / [ 重试 ] [ 用 Edge 打开 ] │
│                                                  │
└──────────────────────────────────────────────────┘
```

- 背景 `surface`；文字/按钮同 token；无渐变、无 emoji 大图标；图标用内联 SVG（Tender 单色线条，`currentColor`）。
- 宽 ≤ 640 居中，垂直居中；支持亮/暗（CSS `prefers-color-scheme` 或路由注入 `App.darkTheme`）。
- 按钮：主 `primaryContainer` / `contentPrimaryContainer`（高 40、圆角 `shapeLg`、字体 `labelLarge`）；次描边 `outlineVariant`。
- 类型：`blocked`（规则名、主机、返回/编辑规则）、`error`（错误码、URL、重试/用 Edge 打开/返回）、`proxy`（代理 host:port 不可达 + 重试/改代理设置/用 Edge 打开）、`google-login`（说明限制 + 用 Edge 打开/忽略）、`unsupported`（通用 + 菜单打开）。
- Google 登录提示优先用布局内 `infoBar`（不打断页面）；仅在导航拦截时用整页。

### 4.10 Toast（独立窗口 `ToastWindow`）

- 360×64；圆角 `shapeLg`（16）；底 `surfaceContainerHigh`；1px `glassBorder`；右下角（任务栏可用区上方 16px，右 16px）；不抢焦点。
- 结构：左图标 20（下载完成/失败）+ 主文字 `bodyMedium`（“xxx 下载完成”）+ 次文字 `caption`（文件名/失败原因）+ 右按钮（“打开”/“打开文件夹”）。
- 4s 自动淡出（hover 暂停计时）；多条纵向堆叠最多 2，其余合并；点击主体打开对应页。

### 4.11 滚动条

- QML 内部页与列表：Tender `ScrollBar`（细 4px、`outline`、hover `contentVariant`，不显示贯穿整条轨道）。
- WebView2 内容：保持 Chromium 默认滚动条，不注入 CSS 覆盖网页样式（主题由站点 `prefers-color-scheme` 自行响应）。

---

## 5. 动效一览

| 场景 | 时长/曲线 | 说明 |
|---|---|---|
| hover / press / 颜色 | 150ms 线性/`curveMain` | 所有按钮、行、标签 |
| 标签新建/关闭 | 200ms opacity + 高度/宽度 220ms `curveOut` | 关闭后相邻标签 160ms 让位 |
| 标签拖拽让位 | 160ms `OutBack` overshoot 1.04 | 松手落位；reduced → 1ms |
| 标签切换内容 | 无动画 | WebView2 可见性切换即时，避免整屏闪 |
| omnibox 下拉 | 140ms opacity 0→1 + y -6→0 | 关闭 100ms |
| 右键菜单 | 120ms opacity + scale 0.98→1 | 关闭 80ms |
| 权限框 | 180ms opacity + scale 0.97→1（窗口） | 不使用全屏遮罩覆盖网页 |
| 查找条 | 150ms opacity + y -6→0 | 内容区 bounds 同步更新，不做 height 动画 |
| 内部页切换 | 180–220ms `curveMain` 淡入 + 12px 上移 | 同 SPEC 内部页 |
| 窗口最大化/还原/贴靠 | 120ms `curveMain`，可中断 | 同 FileWindow；圆角 180ms OutCubic → 0 |
| 窗口打开 | 180ms opacity 0→1 `OutCubic` | `WindowShell.playOpenAnimation`（`Window.opacity`，覆盖 WebView2 子 HWND） |
| 窗口关闭 | 160ms opacity→0 `InCubic` | 标题栏 × 调 `WindowShell.requestClose()`（宿主可先弹关闭确认）；原生 `WM_CLOSE` 同路径；`reducedMotion` 时即时 |
| 窗口最小化/恢复 | 160ms `InCubic` 淡出 / 180ms `OutCubic` 淡入 | 最小化后保持 opacity 0；所有原生最小化入口转 `minimizeWindow()` |
| 加载进度条 | 不确定段 38% 宽 2.6s 循环 | 完成 150ms 淡出 |
| Toast | 200ms 进 / 150ms 出 | 4s 停留 |
| 全部 | `App.reducedMotion` 时 1ms | 取消过冲与位移 |

---

## 6. 键盘、焦点与鼠标

### 6.1 焦点模型

- 焦点区：omnibox、工具栏按钮、标签条、内部页、WebView2 页面、浮层。
- 可见焦点：1.5px `App.accentColor` 内描边（`shapeSm`/`shapeLg`）；键盘导航时出现，鼠标点击不出现（`:focus` 不显式绘制，用 `FocusRing` 组件按 modality 显示）。
- 打开 omnibox 下拉/右键菜单/权限框：焦点进入浮层；关闭后还给原控件（omnibox 下拉还给地址栏；右键菜单还给页面/原控件）。
- 页面焦点时地址栏仍显示当前 URL；点击内容区不抢回焦点（除 Esc 关查找条后主动还焦点给页面）。

### 6.2 Esc 优先级（从高到低，一次只走一级）

1. 关闭当前浮层（右键菜单 / omnibox 下拉 / 菜单 / Toast 除外）。
2. 关闭权限对话框（= 阻止）。
3. 关闭查找条（还焦点给页面）。
4. 停止页面加载。
5. 退出 HTML5 页面全屏。
6. 退出窗口 F11 全屏。
7. 关闭当前标签（若焦点在标签条且无浮层）——仅在标签条焦点时；页面内 Esc 不关标签。

### 6.3 快捷键表

与 `docs/SPEC.md` §6.4 一致，实现为一张共享动作表；此处只列 UI 呈现的 tooltip 文案：

| 按钮 | Tooltip |
|---|---|
| 后退 | 后退 (Alt+←) |
| 前进 | 前进 (Alt+→) |
| 刷新/停止 | 刷新 (F5) / 停止 (Esc) |
| 主页 | 主页 |
| 收藏 | 添加书签 (Ctrl+D) |
| 下载 | 下载 (Ctrl+J) |
| 菜单 | 菜单 |
| 新建标签 | 新建标签页 (Ctrl+T) |
| 查找 | 在页面中查找 (Ctrl+F) |

### 6.4 鼠标

- 中键点击标签 → 关闭；中键点击链接/书签 → 新标签后台打开；中键点击空白 → 无动作。
- 双击标签条空白 → 最大化/还原；拖动标签条空白 → 移窗。
- 标签拖拽/滚动见 §4.1。
- 悬停 500ms 显示全标题 tooltip（独立窗口），移开即关。
- 不实现手势、不实现鼠标悬停放大。

---

## 7. 窗口几何、DPI、多显示器

- 默认 1280×820；最小 760×480；首次居中于主屏可用区（避开任务栏）。
- 记忆上次位置/大小/最大化；启动时若窗口完全在屏外 → 收回到最近屏幕。
- 圆角：normal 28；maximized/snapped 0；过渡 180ms OutCubic。
- 8 向 resize 热区 6px；最大化时不可 resize；拖边贴靠仅左右半屏（与 SPEC 一致）。
- 左右贴靠后（鼠标拖边或 `WindowShell.snapWindow`）在对面半屏居中弹出「贴靠到另一侧」候选框：列出其它 Breezer 窗口与外部应用窗口（最多 8 项，DWM 实时缩略图）；↑↓ 选择、Enter/点击确认、Esc 取消，4s 超时或失焦自动收起；Esc 恢复源窗口前台。
- DPI：全部逻辑像素；WebView2 bounds 用物理像素（`QRect * devicePixelRatio`）；150% 下内容区、菜单定位、tooltip 不得错位（`--grab-window` 截图 + `--probe` 断言）。
- 多显示器：窗口跨屏时以所在屏可用区计算最大化/贴靠与内部页居中。

---

## 8. 可访问性与文字

- 文本最小 12px（caption），正文 14/16；对比度按 M3 角色（不在 contentVariant 上叠加低对比装饰）。
- 所有按钮/开关/标签设置 `Accessible.name`（中文动作名）与 `Accessible.role`；标签条为可切换列表语义；当前标签 `Accessible.selected=true`。
- 键盘可达：标签条（左右键切换、Delete 关闭、Ctrl+Shift+T 恢复）、菜单（↑↓/Enter）、下载操作、规则编辑。
- 焦点陷阱只用于权限对话框；其余浮层关闭后还焦点。
- 减少动效：`motion.reduced` 生效于所有 QML `Behavior` 与窗口几何动画。
- 文案语言：简体中文；技术名词保留原文（URL、WebView2、WebGPU、Range）；错误提示给下一步动作，不只给错误码。
- 文字截断：标题/标签/URL 统一 `ElideRight`/`ElideMiddle`；tooltip 给全文；不换行撑破高。

---

## 9. 反模式（禁止）

- 禁止：彩色标题栏、渐变背景、玻璃模糊盖网页、发光/霓虹、圆角混杂（只有 token 列表里的值）、硬编码颜色。
- 禁止：在 WebView2 内容上叠 QML 层（任何 opacity、任何加载蒙层）；加载状态用工具栏进度线/标签环。
- 禁止：hover 缩放按钮/卡片、自动滚动新闻、推荐内容、新标签页广告、每日壁纸。
- 禁止：把 Edge/Chrome 的菜单、标签形状、设置页布局照搬进来；一律用 Tender 组件语言。
- 禁止：用 `contentVariant` 做长段正文（对比度低）；正文用 `content`。
- 禁止：把浮层做成主窗口内的 `Popup`/overlay 覆盖在内容区（必须独立窗口）；`Dialog` 仅用于内部页/非 WebView2 场景。
- 禁止：在 chrome 上长期显示不可操作的信息（版本号、推广）。

---

## 10. 视觉验收清单（截图与断言）

**objectName（`--grab-window` 用）**：`browserWindow`、`tabStrip`、`toolbar`、`omnibox`、`bookmarkBar`、`findBar`、`infoBar`、`downloadsBar`、`omniboxPopup`、`contextMenuWindow`、`menuWindow`、`permissionDialog`、`tabPreviewWindow`、`toastWindow`、`newTabPage`、`settingsPage`、`historyPage`、`bookmarksPage`、`downloadsPage`、`routingPage`、`diagnosticsPage`、`viewSourcePage`、`ruleDialog`。

**必拍截图（`docs/shots/`，亮/暗各一套，150% DPI）**：

1. 普通窗口：激活标签 + 未激活标签 + 工具栏 + 书签栏 + 网页（B 站/本地页）。
2. 新标签页（亮/暗）。
3. omnibox 下拉（有输入、空输入）。
4. 查找条打开、无结果（error 态）。
5. 书签右键菜单 / 页面右键菜单 / 主菜单（独立窗口）。
6. 权限对话框（摄像头）。
7. 下载页：进行中/暂停/完成/失败四态。
8. 路由页：规则列表 + 规则编辑 Dialog + 测试命中 + 命中日志。
9. 设置页（外观 / 默认浏览器卡片）。
10. 诊断页（全绿 + 缺 codec 红项对照用假数据）。
11. 屏蔽页、网络错误页、代理不可达页、Google 登录提示条。
12. 最大化/贴靠状态（圆角 0、chrome 正常）、F11 全屏、HTML5 全屏（无 chrome）。
13. 150% DPI 与多显示器位置检查（`--probe` JSON 断言 bounds 物理像素）。

**验收纪律**：
- 每个页面对照 Tender 现有截图（`Tender/docs/shots/`）看：圆角、间距、字号、灰度层次是否同一家族。
- 运行 `tools/sync-tender-ui.ps1`：`Expressive.qml` 与选定组件哈希与 Tender 源一致（或列出的有意差异有注释）。
- 代码审查 grep：`qml/` 下无 `#` 颜色字面值（除 `Expressive.qml` / `App.qml`）；无硬编码 `radius:`（除 `Expressive.*`）。

---

## 11. 开放问题

- 窗口控制图标：沿用 FileWindow 的 `— □ ✕` 文本还是换 MDL2/TenderGlyph 矢量（M1 定，二者选一后写入本文件）。
- 新标签页大搜索框是否保留（若与工具栏 omnibox 焦点同步复杂，可简化为纯展示 + 点击聚焦工具栏；M1 试验）。
- 标签条溢出：右侧箭头 + 弹出列表 vs 纯滚轮（M2 前看 20 标签实测）。
- Toast 堆叠上限 2 是否足够（M4 下载并发 3 时验证）。
