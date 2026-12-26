import QtQuick
import Breezer

Item {
    id: page
    objectName: "settingsPage"
    anchors.fill: parent

    property bool clearDialogOpen: false
    property bool clearHistory: true
    property bool clearCache: true
    property bool clearCookies: true
    property bool clearDownloads: true
    // Password manager overlay form state.
    property bool passwordDialogOpen: false
    property string pwHost: ""
    property string pwUser: ""
    property string pwPass: ""
    property string pwNote: ""
    property bool pwShowPass: false

    Connections {
        target: browser
        function onClearDataRequested() { page.clearDialogOpen = true }
    }

    Rectangle {
        anchors.fill: parent
        color: Expressive.surface
    }

    Flickable {
        anchors.fill: parent
        contentWidth: width
        contentHeight: col.implicitHeight + 64
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        Column {
            id: col
            x: Math.max(24, Math.round((parent.width - 880) / 2))
            y: 32
            width: Math.min(880, parent.width - 48)
            spacing: 16

            Text {
                text: "设置"
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 32
                font.weight: Font.Normal
            }
            Text {
                text: "外观、浏览器与关于"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 14
            }
            Item { width: 1; height: 4 }

            InternalNav {
                width: col.width
                current: "settings"
            }

            // ---- 外观 ----
            SectionCard {
                width: col.width
                title: "外观"

                SettingRow {
                    width: parent.width
                    label: "主题"
                    desc: "跟随系统、浅色或深色"
                    Row {
                        spacing: 4
                        SegButton {
                            text: "跟随系统"
                            active: browser.themeMode === "system"
                            onClicked: browser.setThemeMode("system")
                        }
                        SegButton {
                            text: "浅色"
                            active: browser.themeMode === "light"
                            onClicked: browser.setThemeMode("light")
                        }
                        SegButton {
                            text: "深色"
                            active: browser.themeMode === "dark"
                            onClicked: browser.setThemeMode("dark")
                        }
                    }
                }
                // 强调色（20 色圆点）
                Item {
                    width: parent.width
                    height: 78

                    Column {
                        anchors.left: parent.left
                        anchors.leftMargin: 4
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.topMargin: 8
                        spacing: 6
                        Text {
                            text: "强调色"
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: 15
                        }
                        Text {
                            text: "焦点环、激活标签指示条、进度条与选中高亮"
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 12
                        }
                        Flow {
                            width: parent.width
                            spacing: 8
                            Repeater {
                                model: browser ? browser.accentPalette : []
                                delegate: Rectangle {
                                    width: 24
                                    height: 24
                                    radius: 12
                                    color: modelData.color
                                    border.width: browser.accentName === modelData.name ? 2 : 1
                                    border.color: browser.accentName === modelData.name
                                        ? Expressive.content : Expressive.outlineVariant
                                    MouseArea {
                                        id: dotMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        onClicked: browser.setAccent(modelData.name)
                                    }
                                }
                            }
                        }
                    }
                }
                SettingRow {
                    width: parent.width
                    label: "显示收藏夹栏"
                    desc: "鼠标靠近窗口左边缘时滑出收藏夹栏"
                    ToggleSwitch {
                        checked: browser.showBookmarksBar
                        onToggled: (value) => browser.setShowBookmarksBar(value)
                    }
                }
                SettingRow {
                    width: parent.width
                    label: "减少动效"
                    desc: "关闭弹簧与位移动效"
                    ToggleSwitch {
                        checked: browser.reducedMotion
                        onToggled: (value) => browser.setReducedMotion(value)
                    }
                }
            }

            // ---- 浏览器 ----
            SectionCard {
                width: col.width
                title: "浏览器"

                SettingRow {
                    width: parent.width
                    label: "搜索引擎"
                    desc: "omnibox 输入搜索词时使用"
                    Row {
                        spacing: 4
                        SegButton {
                            text: "Bing"
                            active: browser.searchEngine === "bing"
                            onClicked: browser.setSearchEngine("bing")
                        }
                        SegButton {
                            text: "百度"
                            active: browser.searchEngine === "baidu"
                            onClicked: browser.setSearchEngine("baidu")
                        }
                        SegButton {
                            text: "Google"
                            active: browser.searchEngine === "google"
                            onClicked: browser.setSearchEngine("google")
                        }
                        SegButton {
                            text: "DuckDuckGo"
                            active: browser.searchEngine === "duckduckgo"
                            onClicked: browser.setSearchEngine("duckduckgo")
                        }
                    }
                }
                SettingRow {
                    width: parent.width
                    label: "地址栏搜索建议"
                    desc: "输入搜索词时向当前搜索引擎请求补全建议（输入内容会发送到搜索引擎）"
                    ToggleSwitch {
                        checked: browser.searchSuggestions
                        onToggled: (value) => browser.setSearchSuggestions(value)
                    }
                }
                SettingRow {
                    width: parent.width
                    label: "允许开发者工具"
                    desc: "F12 与右键「检查」；关闭后不可打开"
                    ToggleSwitch {
                        checked: browser.devToolsEnabled
                        onToggled: (value) => browser.setDevToolsEnabled(value)
                    }
                }
                SettingRow {
                    width: parent.width
                    label: "启动恢复会话"
                    desc: "仅异常退出（崩溃、强制结束、断电）后恢复上次窗口与标签；正常关闭不恢复"
                    ToggleSwitch {
                        checked: browser.restoreSession
                        onToggled: (value) => browser.setRestoreSession(value)
                    }
                }
                SettingRow {
                    width: parent.width
                    label: "关闭前确认进行中的下载"
                    desc: "有下载进行中时关闭窗口先确认一次（关闭会暂停下载并保留 .part）"
                    ToggleSwitch {
                        checked: browser.confirmCloseWithDownloads
                        onToggled: (value) => browser.setConfirmCloseWithDownloads(value)
                    }
                }
            }

            // ---- 默认浏览器 ----
            SectionCard {
                width: col.width
                title: "默认浏览器"

                SettingRow {
                    width: parent.width
                    label: browser.defaultBrowser ? "当前是默认浏览器" : "当前不是默认浏览器"
                    desc: "注册 http/https 能力后，在 Windows 设置中把 Breezer 设为默认（不修改 HKLM）"
                    DialogButton {
                        text: "设为默认…"
                        onClicked: browser.openDefaultAppsSettings()
                    }
                }
                SettingRow {
                    width: parent.width
                    label: "接管 .html / .htm 文件"
                    desc: "在「打开方式」中声明 Breezer（默认关闭；不改变当前默认浏览器）"
                    ToggleSwitch {
                        checked: browser.takeoverHtml
                        onToggled: (value) => browser.setTakeoverHtml(value)
                    }
                }
                SettingRow {
                    width: parent.width
                    label: browser.pdfDefault ? "当前默认 PDF：Breezer" : "当前默认 PDF 不是 Breezer"
                    desc: "Breezer 已注册到「打开方式」；Windows 11 保护 .pdf 默认关联，需在系统设置中确认"
                    DialogButton {
                        text: "设为默认 PDF…"
                        onClicked: browser.openPdfDefaultSettings()
                    }
                }
                Text {
                    width: parent.width
                    leftPadding: 4
                    bottomPadding: 8
                    text: "点击「设为默认…／设为默认 PDF…」会打开系统设置页面：按提示把 Breezer 设为对应默认程序。"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }
            }

            // ---- 路由与代理 ----
            SectionCard {
                width: col.width
                title: "路由与代理"
                InfoRow {
                    width: parent.width
                    label: "规则、命中与出口代理"
                    value: (browser ? browser.routingRules.length : 0) + " 条规则 · "
                           + (browser && browser.proxyMode === "direct" ? "直连"
                              : browser && browser.proxyMode === "custom"
                                ? "自定义代理 " + browser.proxyHost + ":" + browser.proxyPort
                                : "跟随系统代理")
                    buttonText: "打开"
                    onButtonClicked: browser.openInternal("routing")
                }
            }

            // ---- 下载 ----
            SectionCard {
                width: col.width
                title: "下载"

                SettingRow {
                    width: parent.width
                    label: "下载目录"
                    desc: browser.downloadDir
                    DialogButton {
                        text: "打开文件夹"
                        onClicked: browser.openDownloadDir()
                    }
                }
                SettingRow {
                    width: parent.width
                    label: "分段下载引擎"
                    desc: "http(s) 下载走自研分段引擎（暂停/继续/断点续传）；关闭后全部走 WebView2 原生"
                    ToggleSwitch {
                        checked: browser.downloadSegmented
                        onToggled: (value) => browser.setDownloadSegmented(value)
                    }
                }
                SettingRow {
                    width: parent.width
                    label: "单任务流数上限"
                    desc: "1–16 条并行连接（默认 4；起 2，按速率自适应、停滞降流）"
                    DialogButton {
                        text: "−"
                        onClicked: browser.setDownloadStreams(browser.downloadStreams - 1)
                    }
                    Text {
                        width: 28
                        height: 32
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        text: browser.downloadStreams
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 14
                    }
                    DialogButton {
                        text: "+"
                        onClicked: browser.setDownloadStreams(browser.downloadStreams + 1)
                    }
                }
                SettingRow {
                    width: parent.width
                    label: "并发下载任务"
                    desc: "同时进行的分段任务数（1–8，默认 3）；超出部分排队"
                    DialogButton {
                        text: "−"
                        onClicked: browser.setDownloadConcurrency(browser.downloadConcurrency - 1)
                    }
                    Text {
                        width: 28
                        height: 32
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        text: browser.downloadConcurrency
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 14
                    }
                    DialogButton {
                        text: "+"
                        onClicked: browser.setDownloadConcurrency(browser.downloadConcurrency + 1)
                    }
                }
            }

            // ---- 数据 ----
            SectionCard {
                width: col.width
                title: "数据"

                SettingRow {
                    width: parent.width
                    label: "历史记录条数上限"
                    desc: "超过上限时裁剪最早访问的条目（100–100000，默认 5000）"
                    DialogButton {
                        text: "−"
                        onClicked: browser.setHistoryMaxItems(browser.historyMaxItems - 500)
                    }
                    Text {
                        width: 56
                        height: 32
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        text: browser ? String(browser.historyMaxItems) : ""
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 14
                    }
                    DialogButton {
                        text: "+"
                        onClicked: browser.setHistoryMaxItems(browser.historyMaxItems + 500)
                    }
                }
                SettingRow {
                    width: parent.width
                    label: "清除浏览数据…"
                    desc: "勾选历史记录、缓存与 Cookie、下载记录后清除（不删除已下载文件）"
                    DialogButton {
                        text: "清除浏览数据…"
                        onClicked: page.clearDialogOpen = true
                    }
                }
            }

            // ---- 密码与 Cookie ----
            SectionCard {
                width: col.width
                title: "密码与 Cookie"

                SettingRow {
                    width: parent.width
                    label: "密码管理器"
                    desc: "已保存 " + (browser ? browser.passwords.length : 0)
                          + " 条登录信息 · DPAPI 加密（仅当前 Windows 用户可解密）"
                    DialogButton {
                        text: "管理密码…"
                        onClicked: page.passwordDialogOpen = true
                    }
                }
                SettingRow {
                    width: parent.width
                    label: "自动填充已保存的密码"
                    desc: "页面加载后自动填入空登录表单；不匹配的站点不会填充"
                    ToggleSwitch {
                        checked: browser.passwordAutofill
                        onToggled: (value) => browser.setPasswordAutofill(value)
                    }
                }
                SettingRow {
                    width: parent.width
                    label: "从 Edge 导入密码"
                    desc: "读取 Edge Login Data（v10 DPAPI 可解密；v20 App-Bound 需从 Edge 导出 CSV 再导入）"
                    DialogButton {
                        text: "从 Edge 导入"
                        onClicked: browser.importEdgePasswords()
                    }
                    DialogButton {
                        text: "导入 CSV…"
                        onClicked: browser.importPasswordsFile()
                    }
                }
                SettingRow {
                    width: parent.width
                    label: "导入 Cookie"
                    desc: "从 Edge 导入或导入 Netscape cookies.txt（Edge 运行时数据库被占用，可先导出文件）"
                    DialogButton {
                        text: "从 Edge 导入"
                        onClicked: browser.importEdgeCookies()
                    }
                    DialogButton {
                        text: "导入文件…"
                        onClicked: browser.importCookiesFile()
                    }
                }
            }

            // ---- 站点权限 ----
            SectionCard {
                width: col.width
                title: "站点权限"

                Text {
                    visible: browser && browser.permissions.length === 0
                    width: parent.width
                    height: 48
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: "没有保存的站点权限（在权限弹窗中选择「始终允许」后显示在这里）"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 13
                }
                Repeater {
                    model: browser ? browser.permissions : []
                    delegate: Item {
                        width: parent ? parent.width : 0
                        height: 52

                        Column {
                            anchors.left: parent.left
                            anchors.leftMargin: 4
                            anchors.right: permActions.left
                            anchors.rightMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 2
                            Text {
                                text: modelData.origin + " · " + modelData.kindName
                                color: Expressive.content
                                font.family: Expressive.fontFamily
                                font.pixelSize: 14
                                elide: Text.ElideMiddle
                                width: parent.width
                            }
                            Text {
                                text: "当前：" + modelData.decisionName
                                color: modelData.decision === 1 ? Expressive.primary : Expressive.error
                                font.family: Expressive.fontFamily
                                font.pixelSize: 12
                            }
                        }
                        Row {
                            id: permActions
                            anchors.right: parent.right
                            anchors.rightMargin: 4
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 6
                            DialogButton {
                                text: "允许"
                                onClicked: browser.setPermissionDecision(modelData.origin, modelData.kind, 1)
                            }
                            DialogButton {
                                text: "阻止"
                                onClicked: browser.setPermissionDecision(modelData.origin, modelData.kind, 2)
                            }
                            DialogButton {
                                text: "移除"
                                onClicked: browser.setPermissionDecision(modelData.origin, modelData.kind, 0)
                            }
                        }
                    }
                }
            }

            // ---- 关于 ----
            SectionCard {
                width: col.width
                title: "关于"

                InfoRow {
                    width: parent.width
                    label: "版本"
                    value: "Breezer " + browser.appVersion
                }
                InfoRow {
                    width: parent.width
                    label: "WebView2 Runtime"
                    value: browser.webView2Version.length > 0 ? browser.webView2Version : "检测中…"
                }
                InfoRow {
                    width: parent.width
                    label: "配置目录"
                    value: browser.configDir
                    buttonText: "打开"
                    onButtonClicked: browser.openConfigDir()
                }
            }
        }
    }

    // ---- 清除浏览数据 dialog (page overlay) ----
    Rectangle {
        id: clearOverlay
        visible: page.clearDialogOpen
        anchors.fill: parent
        z: 100
        color: Expressive.scrim
        onVisibleChanged: if (visible) clearOverlayPop.start()
        ParallelAnimation {
            id: clearOverlayPop
            NumberAnimation {
                target: clearOverlay
                property: "opacity"
                from: 0
                to: 1
                duration: browser && browser.reducedMotion ? 1 : 160
                easing.type: Easing.OutCubic
            }
            NumberAnimation {
                target: clearCard
                property: "scale"
                from: 0.94
                to: 1
                duration: browser && browser.reducedMotion ? 1 : 180
                easing.type: Easing.OutCubic
            }
        }

        MouseArea {
            anchors.fill: parent
            onClicked: page.clearDialogOpen = false
        }

        Rectangle {
            id: clearCard
            width: 400
            height: clearCol.implicitHeight + 44
            anchors.centerIn: parent
            radius: Expressive.shapeXl
            color: Expressive.surfaceContainer
            border.width: 1
            border.color: Expressive.glassBorder

            Column {
                id: clearCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 22
                spacing: 10

                Text {
                    text: "清除浏览数据"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: 16
                    font.weight: Font.Medium
                }
                Text {
                    text: "选择要清除的内容："
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                }
                CheckRow {
                    label: "历史记录"
                    checked: page.clearHistory
                    onToggled: (v) => page.clearHistory = v
                }
                CheckRow {
                    label: "缓存"
                    checked: page.clearCache
                    onToggled: (v) => page.clearCache = v
                }
                CheckRow {
                    label: "Cookie 与站点数据"
                    checked: page.clearCookies
                    onToggled: (v) => page.clearCookies = v
                }
                CheckRow {
                    label: "下载记录（不删除已下载文件）"
                    checked: page.clearDownloads
                    onToggled: (v) => page.clearDownloads = v
                }
                Row {
                    width: parent.width
                    spacing: 8
                    layoutDirection: Qt.RightToLeft

                    DialogButton {
                        text: "清除"
                        onClicked: {
                            browser.clearBrowsingData(page.clearHistory, page.clearCache,
                                                      page.clearCookies, page.clearDownloads)
                            page.clearDialogOpen = false
                        }
                    }
                    DialogButton {
                        text: "取消"
                        onClicked: page.clearDialogOpen = false
                    }
                }
            }
        }
    }

    // ---- password manager overlay ----
    Rectangle {
        id: pwOverlay
        visible: page.passwordDialogOpen
        anchors.fill: parent
        z: 100
        color: Expressive.scrim
        onVisibleChanged: if (visible) pwOverlayPop.start()
        ParallelAnimation {
            id: pwOverlayPop
            NumberAnimation {
                target: pwOverlay
                property: "opacity"
                from: 0
                to: 1
                duration: browser && browser.reducedMotion ? 1 : 160
                easing.type: Easing.OutCubic
            }
            NumberAnimation {
                target: pwCard
                property: "scale"
                from: 0.94
                to: 1
                duration: browser && browser.reducedMotion ? 1 : 180
                easing.type: Easing.OutCubic
            }
        }

        MouseArea {
            anchors.fill: parent
            onClicked: page.passwordDialogOpen = false
        }

        Rectangle {
            id: pwCard
            width: Math.min(600, page.width - 48)
            height: Math.min(640, page.height - 64)
            anchors.centerIn: parent
            radius: Expressive.shapeXl
            color: Expressive.surfaceContainer
            border.width: 1
            border.color: Expressive.glassBorder

            MouseArea { anchors.fill: parent }

            Column {
                id: pwCol
                anchors.fill: parent
                anchors.margins: 20
                spacing: 10

                Row {
                    width: parent.width
                    Text {
                        width: parent.width - 36
                        text: "密码管理器"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 18
                        font.weight: Font.Medium
                    }
                    Rectangle {
                        width: 28
                        height: 28
                        radius: Expressive.shapeFull
                        color: pwCloseMouse.containsMouse ? Expressive.hover : "transparent"
                        Text {
                            anchors.centerIn: parent
                            text: "\uE8BB"
                            color: Expressive.contentVariant
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 10
                        }
                        MouseArea {
                            id: pwCloseMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: page.passwordDialogOpen = false
                        }
                    }
                }

                // Saved credentials list.
                Rectangle {
                    width: parent.width
                    height: parent.height - 230
                    radius: Expressive.shapeLg
                    color: Expressive.surfaceContainerLow
                    border.width: 1
                    border.color: Expressive.outlineVariant
                    clip: true

                    Text {
                        visible: (!browser || browser.passwords.length === 0)
                        anchors.centerIn: parent
                        text: "尚未保存任何密码"
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: 13
                    }
                    Flickable {
                        anchors.fill: parent
                        anchors.margins: 6
                        contentWidth: width
                        contentHeight: pwList.implicitHeight
                        clip: true

                        Column {
                            id: pwList
                            width: parent.width
                            spacing: 2
                            Repeater {
                                model: browser ? browser.passwords : []
                                delegate: Rectangle {
                                    width: pwList.width
                                    height: 40
                                    radius: Expressive.shapeSm
                                    color: pwRowMouse.containsMouse ? Expressive.hover : "transparent"
                                    Column {
                                        anchors.left: parent.left
                                        anchors.leftMargin: 10
                                        anchors.right: pwDel.left
                                        anchors.rightMargin: 8
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: 1
                                        Text {
                                            width: parent.width
                                            text: modelData.host + (modelData.username.length > 0
                                                                    ? "  ·  " + modelData.username : "")
                                            color: Expressive.content
                                            font.family: Expressive.fontFamily
                                            font.pixelSize: 13
                                            elide: Text.ElideRight
                                        }
                                        Text {
                                            visible: (modelData.note || "").length > 0
                                            width: parent.width
                                            text: modelData.note || ""
                                            color: Expressive.contentVariant
                                            font.family: Expressive.fontFamily
                                            font.pixelSize: 11
                                            elide: Text.ElideRight
                                        }
                                    }
                                    Rectangle {
                                        id: pwDel
                                        width: 30
                                        height: 30
                                        anchors.right: parent.right
                                        anchors.rightMargin: 6
                                        anchors.verticalCenter: parent.verticalCenter
                                        radius: Expressive.shapeFull
                                        color: pwDelMouse.containsMouse ? Expressive.error : "transparent"
                                        Text {
                                            anchors.centerIn: parent
                                            text: "\uE74D"
                                            color: pwDelMouse.containsMouse
                                                ? Expressive.contentError : Expressive.contentVariant
                                            font.family: "Segoe MDL2 Assets"
                                            font.pixelSize: 12
                                        }
                                        MouseArea {
                                            id: pwDelMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            onClicked: browser.removePassword(modelData.id)
                                        }
                                    }
                                    MouseArea {
                                        id: pwRowMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        z: -1
                                    }
                                }
                            }
                        }
                    }
                }

                // Add credential form.
                Text {
                    text: "添加或更新登录信息"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                }
                Row {
                    width: parent.width
                    spacing: 8
                    Rectangle {
                        width: (parent.width - 8) / 2
                        height: 36
                        radius: Expressive.shapeLg
                        color: Expressive.surfaceContainerHigh
                        border.width: 1
                        border.color: pwHostInput.activeFocus ? Expressive.primary : Expressive.outlineVariant
                        TextInput {
                            id: pwHostInput
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            verticalAlignment: TextInput.AlignVCenter
                            color: Expressive.content
                            selectionColor: Expressive.primaryContainer
                            selectedTextColor: Expressive.contentPrimaryContainer
                            font.family: Expressive.fontFamily
                            font.pixelSize: 13
                            clip: true
                            text: page.pwHost
                            onTextEdited: page.pwHost = text
                            onAccepted: pwUserInput.forceActiveFocus()
                        }
                        Text {
                            visible: pwHostInput.text.length === 0
                            anchors.left: parent.left
                            anchors.leftMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: "网站主机（如 example.com）"
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 12
                        }
                    }
                    Rectangle {
                        width: (parent.width - 8) / 2
                        height: 36
                        radius: Expressive.shapeLg
                        color: Expressive.surfaceContainerHigh
                        border.width: 1
                        border.color: pwUserInput.activeFocus ? Expressive.primary : Expressive.outlineVariant
                        TextInput {
                            id: pwUserInput
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            verticalAlignment: TextInput.AlignVCenter
                            color: Expressive.content
                            selectionColor: Expressive.primaryContainer
                            selectedTextColor: Expressive.contentPrimaryContainer
                            font.family: Expressive.fontFamily
                            font.pixelSize: 13
                            clip: true
                            text: page.pwUser
                            onTextEdited: page.pwUser = text
                            onAccepted: pwPassInput.forceActiveFocus()
                        }
                        Text {
                            visible: pwUserInput.text.length === 0
                            anchors.left: parent.left
                            anchors.leftMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: "用户名"
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 12
                        }
                    }
                }
                Row {
                    width: parent.width
                    spacing: 8
                    Rectangle {
                        width: parent.width - pwGenBtn.width - pwShowBtn.width - 16
                        height: 36
                        radius: Expressive.shapeLg
                        color: Expressive.surfaceContainerHigh
                        border.width: 1
                        border.color: pwPassInput.activeFocus ? Expressive.primary : Expressive.outlineVariant
                        TextInput {
                            id: pwPassInput
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            verticalAlignment: TextInput.AlignVCenter
                            color: Expressive.content
                            selectionColor: Expressive.primaryContainer
                            selectedTextColor: Expressive.contentPrimaryContainer
                            font.family: Expressive.fontFamily
                            font.pixelSize: 13
                            clip: true
                            echoMode: page.pwShowPass ? TextInput.Normal : TextInput.Password
                            text: page.pwPass
                            onTextEdited: page.pwPass = text
                            onAccepted: pwSaveBtn.save()
                        }
                        Text {
                            visible: pwPassInput.text.length === 0
                            anchors.left: parent.left
                            anchors.leftMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: "密码"
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 12
                        }
                    }
                    DialogButton {
                        id: pwShowBtn
                        text: page.pwShowPass ? "隐藏" : "显示"
                        onClicked: page.pwShowPass = !page.pwShowPass
                    }
                    DialogButton {
                        id: pwGenBtn
                        text: "生成密码"
                        onClicked: {
                            page.pwPass = browser.generatePassword()
                            page.pwShowPass = true
                        }
                    }
                }
                Row {
                    width: parent.width
                    spacing: 8
                    Rectangle {
                        width: parent.width - pwSaveBtn.width - 8
                        height: 36
                        radius: Expressive.shapeLg
                        color: Expressive.surfaceContainerHigh
                        border.width: 1
                        border.color: pwNoteInput.activeFocus ? Expressive.primary : Expressive.outlineVariant
                        TextInput {
                            id: pwNoteInput
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            verticalAlignment: TextInput.AlignVCenter
                            color: Expressive.content
                            selectionColor: Expressive.primaryContainer
                            selectedTextColor: Expressive.contentPrimaryContainer
                            font.family: Expressive.fontFamily
                            font.pixelSize: 13
                            clip: true
                            text: page.pwNote
                            onTextEdited: page.pwNote = text
                            onAccepted: pwSaveBtn.save()
                        }
                        Text {
                            visible: pwNoteInput.text.length === 0
                            anchors.left: parent.left
                            anchors.leftMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: "备注（可选）"
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 12
                        }
                    }
                    Rectangle {
                        id: pwSaveBtn
                        width: 84
                        height: 36
                        radius: Expressive.shapeLg
                        color: pwSaveMouse.containsMouse ? Expressive.primary : Expressive.primaryContainer
                        function save() {
                            if (page.pwHost.trim().length === 0 || page.pwPass.length === 0)
                                return
                            browser.addPassword(page.pwHost, page.pwUser, page.pwPass, page.pwNote)
                            page.pwHost = ""
                            page.pwUser = ""
                            page.pwPass = ""
                            page.pwNote = ""
                            page.pwShowPass = false
                        }
                        Text {
                            anchors.centerIn: parent
                            text: "保存"
                            color: Expressive.contentPrimaryContainer
                            font.family: Expressive.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Medium
                        }
                        MouseArea {
                            id: pwSaveMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: pwSaveBtn.save()
                        }
                    }
                }
            }
        }
    }

    component CheckRow: Item {
        property string label: ""
        property bool checked: true
        signal toggled(bool value)
        width: parent ? parent.width : 0
        height: 36

        Rectangle {
            id: box
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            width: 20
            height: 20
            radius: Expressive.shapeXs
            color: parent.checked ? Expressive.primary : "transparent"
            border.width: 1
            border.color: parent.checked ? Expressive.primary : Expressive.outline
            Text {
                anchors.centerIn: parent
                visible: parent.parent.checked
                text: "\uE73E"
                color: Expressive.contentPrimary
                font.family: "Segoe MDL2 Assets"
                font.pixelSize: 11
            }
        }
        Text {
            anchors.left: box.right
            anchors.leftMargin: 10
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: parent.label
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 14
            elide: Text.ElideRight
        }
        MouseArea {
            anchors.fill: parent
            onClicked: parent.toggled(!parent.checked)
        }
    }

    component SectionCard: Column {
        id: card
        property string title: ""
        default property alias content: bodyColumn.data
        spacing: 8

        Text {
            text: card.title
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 14
            font.weight: Font.Medium
        }
        Rectangle {
            width: card.width
            height: bodyColumn.implicitHeight + 16
            radius: Expressive.shapeLgInc
            color: Expressive.surfaceContainerLow
            border.width: 1
            border.color: Expressive.outlineVariant

            Column {
                id: bodyColumn
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 8
                spacing: 0
            }
        }
    }

    component SettingRow: Item {
        property string label: ""
        property string desc: ""
        property var control: null
        default property alias content: controlSlot.data
        height: 60

        Column {
            anchors.left: parent.left
            anchors.right: controlSlot.left
            anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text {
                text: parent.parent.label
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 15
            }
            Text {
                width: parent.parent.width
                text: parent.parent.desc
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 12
                elide: Text.ElideMiddle
            }
        }
        Row {
            id: controlSlot
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
        }
    }

    component InfoRow: Item {
        property string label: ""
        property string value: ""
        property string buttonText: ""
        signal buttonClicked()
        height: 44

        Text {
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            text: parent.label
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 14
        }
        Text {
            anchors.left: parent.left
            anchors.leftMargin: 160
            anchors.right: infoButton.visible ? infoButton.left : parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            text: parent.value
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 14
            elide: Text.ElideMiddle
        }
        DialogButton {
            id: infoButton
            visible: parent.buttonText.length > 0
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: parent.buttonText
            onClicked: parent.buttonClicked()
        }
    }

    component ToggleSwitch: Rectangle {
        property bool checked: false
        property bool hovered: toggleMouse.containsMouse
        signal toggled(bool value)
        width: 44
        height: 24
        radius: Expressive.shapeFull
        color: checked ? Expressive.primary : Expressive.surfaceContainerHighest
        border.width: checked ? 0 : 1
        border.color: Expressive.outline

        Rectangle {
            x: checked ? parent.width - width - 3 : 3
            y: 3
            width: 18
            height: 18
            radius: Expressive.shapeFull
            color: checked ? Expressive.contentPrimary : Expressive.contentVariant
        }
        MouseArea {
            id: toggleMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: parent.toggled(!parent.checked)
        }
    }

    component SegButton: Rectangle {
        property string text: ""
        property bool active: false
        signal clicked()
        implicitWidth: segText.implicitWidth + 24
        height: 32
        radius: Expressive.shapeFull
        color: active ? Expressive.primaryContainer
             : (segMouse.containsMouse ? Expressive.hover : Expressive.surfaceContainerHigh)

        Text {
            id: segText
            anchors.centerIn: parent
            text: parent.text
            color: parent.active ? Expressive.contentPrimaryContainer : Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 13
            font.weight: parent.active ? Font.Medium : Font.Normal
        }
        MouseArea {
            id: segMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: parent.clicked()
        }
    }

    component DialogButton: Rectangle {
        property string text: ""
        signal clicked()
        implicitWidth: btnText.implicitWidth + 20
        height: 32
        radius: Expressive.shapeLg
        color: btnMouse.containsMouse ? Expressive.surfaceContainerHighest : Expressive.surfaceContainerHigh
        border.width: 1
        border.color: Expressive.outlineVariant

        Text {
            id: btnText
            anchors.centerIn: parent
            text: parent.text
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 13
        }
        MouseArea {
            id: btnMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: parent.clicked()
        }
    }
}
