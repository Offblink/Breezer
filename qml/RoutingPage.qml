import QtQuick
import Breezer

Item {
    id: page
    objectName: "routingPage"
    anchors.fill: parent

    readonly property var rules: browser ? browser.routingRules : []
    readonly property var hits: browser ? browser.routeHits : []
    readonly property var testResult: browser ? browser.routeTestResult : ({})
    property bool hitsExpanded: true
    property string proxyModeDraft: "system"
    property string proxyError: ""
    property string proxySavedHint: ""

    Component.onCompleted: loadProxyDrafts()

    function loadProxyDrafts() {
        if (!browser)
            return
        proxyModeDraft = browser.proxyMode
        proxyHostInput.text = browser.proxyHost
        proxyPortInput.text = browser.proxyPort > 0 ? String(browser.proxyPort) : ""
        proxyBypassInput.text = browser.proxyBypass
        proxyError = ""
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

            Item {
                width: col.width
                height: 64

                Column {
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4
                    Text {
                        text: "路由与代理"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 32
                        font.weight: Font.Normal
                    }
                    Text {
                        text: "本地规则路由、命中日志与出口代理"
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: 13
                    }
                }
                PrimaryButton {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    text: "新建规则"
                    onClicked: ruleDialog.openFor(null)
                }
            }

            InternalNav {
                width: col.width
                current: "routing"
            }

            // ---- total switch ----
            SectionCard {
                width: col.width
                title: "总开关"
                SettingRow {
                    width: parent.width
                    label: "启用路由规则"
                    desc: "关闭后所有请求直连，规则不参与；命中日志保留"
                    ToggleSwitch {
                        checked: browser ? browser.routingEnabled : false
                        onToggled: (value) => browser.setRoutingEnabled(value)
                    }
                }
            }

            // ---- rules ----
            SectionCard {
                width: col.width
                title: "路由规则" + (page.rules.length > 0 ? "（" + page.rules.length + "）" : "")

                Text {
                    visible: page.rules.length === 0
                    width: parent.width
                    height: 56
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: "还没有路由规则。点击右上角「新建规则」添加。"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 13
                }

                Repeater {
                    model: page.rules
                    delegate: Rectangle {
                        width: parent ? parent.width : 0
                        height: 64
                        radius: Expressive.shapeMd
                        color: rowMouse.containsMouse ? Expressive.hover : "transparent"

                        MouseArea {
                            id: rowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.NoButton
                        }

                        Row {
                            anchors.left: parent.left
                            anchors.leftMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 12

                            ToggleSwitch {
                                anchors.verticalCenter: parent.verticalCenter
                                checked: modelData.enabled
                                onToggled: (value) => browser.setRuleEnabled(modelData.id, value)
                            }
                            Column {
                                anchors.verticalCenter: parent.verticalCenter
                                width: col.width - 360
                                spacing: 4
                                Row {
                                    spacing: 8
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: modelData.summary
                                        color: Expressive.content
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: 15
                                        elide: Text.ElideRight
                                        width: Math.min(implicitWidth, parent.parent.width - 170)
                                    }
                                    Chip { text: modelData.scopeLabel }
                                    Chip {
                                        text: modelData.actionLabel
                                        accent: true
                                    }
                                }
                                Text {
                                    width: parent.width
                                    text: modelData.target.length > 0
                                          ? (modelData.action === "localSite"
                                             ? modelData.target + "  ·  fallback: " + modelData.fallback
                                             : modelData.target)
                                          : "屏蔽命中请求（无需目标）"
                                    color: Expressive.contentVariant
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: 12
                                    elide: Text.ElideMiddle
                                }
                            }
                        }

                        Row {
                            anchors.right: parent.right
                            anchors.rightMargin: 4
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 2

                            IconButton {
                                glyph: "\uE74A"
                                enabledOpacity: index > 0 ? 1.0 : 0.25
                                onClicked: if (index > 0) browser.moveRule(modelData.id, -1)
                            }
                            IconButton {
                                glyph: "\uE74B"
                                enabledOpacity: index < page.rules.length - 1 ? 1.0 : 0.25
                                onClicked: if (index < page.rules.length - 1) browser.moveRule(modelData.id, 1)
                            }
                            IconButton {
                                glyph: "\uE70F"
                                onClicked: ruleDialog.openFor(modelData)
                            }
                            IconButton {
                                glyph: "\uE74D"
                                onClicked: browser.removeRule(modelData.id)
                            }
                        }
                    }
                }
            }

            // ---- test ----
            SectionCard {
                width: col.width
                title: "测试命中"
                Item {
                    width: parent.width
                    height: 52
                    Row {
                        anchors.fill: parent
                        anchors.leftMargin: 4
                        anchors.rightMargin: 4
                        spacing: 8
                        InputField {
                            id: testInput
                            width: parent.width - testButton.width - 8
                            placeholder: "输入 URL 测试命中规则，例如 https://example.com/a"
                            onSubmitted: browser.testRoute(text)
                        }
                        PrimaryButton {
                            id: testButton
                            anchors.verticalCenter: parent.verticalCenter
                            text: "测试"
                            onClicked: browser.testRoute(testInput.text)
                        }
                    }
                }
                Text {
                    visible: page.testResult && page.testResult.url !== undefined
                    width: parent.width
                    leftPadding: 4
                    bottomPadding: 4
                    text: {
                        if (!page.testResult || page.testResult.url === undefined)
                            return ""
                        if (page.testResult.matched) {
                            var target = page.testResult.target && page.testResult.target.length > 0
                                ? " → " + page.testResult.target : ""
                            return "命中 " + page.testResult.ruleId + " · "
                                + page.testResult.matchLabel + ": " + page.testResult.pattern
                                + " → " + page.testResult.actionLabel + target
                        }
                        if (page.testResult.enabled === false)
                            return "未命中（路由总开关已关闭）"
                        return "未命中任何规则"
                    }
                    color: page.testResult && page.testResult.matched
                           ? Expressive.primary : Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                }
            }

            // ---- hit log ----
            SectionCard {
                width: col.width
                title: "命中日志"

                Row {
                    width: parent.width
                    height: 32
                    leftPadding: 4
                    rightPadding: 4
                    visible: page.hits.length === 0 || page.hitsExpanded

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 140
                        text: page.hits.length === 0
                              ? "尚无命中记录（最近 200 条保存在内存中，重启清空）"
                              : "最近 " + page.hits.length + " 条（最新在前，仅内存）"
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                    TextButton {
                        anchors.right: parent.right
                        anchors.rightMargin: 60
                        visible: page.hits.length > 0
                        text: page.hitsExpanded ? "收起" : "展开"
                        onClicked: page.hitsExpanded = !page.hitsExpanded
                    }
                    TextButton {
                        anchors.right: parent.right
                        visible: page.hits.length > 0
                        text: "清空"
                        onClicked: browser.clearRouteHits()
                    }
                }

                Repeater {
                    model: page.hitsExpanded ? page.hits : []
                    delegate: Rectangle {
                        width: parent ? parent.width : 0
                        height: 36
                        radius: Expressive.shapeSm
                        color: "transparent"

                        Row {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 8
                            spacing: 12
                            Text {
                                width: 56
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.time
                                color: Expressive.contentVariant
                                font.family: "Consolas"
                                font.pixelSize: 12
                            }
                            Text {
                                width: 150
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.host
                                color: Expressive.content
                                font.family: Expressive.fontFamily
                                font.pixelSize: 13
                                elide: Text.ElideRight
                            }
                            Text {
                                width: 96
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.ruleId
                                color: Expressive.contentVariant
                                font.family: "Consolas"
                                font.pixelSize: 12
                                elide: Text.ElideRight
                            }
                            Text {
                                width: 70
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.actionLabel
                                color: Expressive.primary
                                font.family: Expressive.fontFamily
                                font.pixelSize: 12
                            }
                            Text {
                                width: parent.width - 56 - 150 - 96 - 70 - 48
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.url
                                color: Expressive.contentVariant
                                font.family: Expressive.fontFamily
                                font.pixelSize: 12
                                elide: Text.ElideMiddle
                            }
                        }
                    }
                }
            }

            // ---- proxy ----
            SectionCard {
                width: col.width
                title: "出口代理"

                SettingRow {
                    width: parent.width
                    label: "代理模式"
                    desc: "页面与下载共用；修改需重启浏览器生效"
                    Row {
                        spacing: 4
                        SegButton {
                            text: "跟随系统"
                            active: page.proxyModeDraft === "system"
                            onClicked: page.proxyModeDraft = "system"
                        }
                        SegButton {
                            text: "直连"
                            active: page.proxyModeDraft === "direct"
                            onClicked: page.proxyModeDraft = "direct"
                        }
                        SegButton {
                            text: "自定义"
                            active: page.proxyModeDraft === "custom"
                            onClicked: page.proxyModeDraft = "custom"
                        }
                    }
                }

                Item {
                    width: parent.width
                    height: page.proxyModeDraft === "custom" ? customCol.implicitHeight + 16 : 0
                    visible: page.proxyModeDraft === "custom"

                    Column {
                        id: customCol
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 8
                        spacing: 8

                        Row {
                            width: parent.width
                            spacing: 8
                            Column {
                                width: parent.width - 140
                                spacing: 4
                                Text {
                                    text: "主机与端口（HTTP 代理）"
                                    color: Expressive.contentVariant
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: 12
                                }
                                Row {
                                    width: parent.width
                                    spacing: 8
                                    InputField {
                                        id: proxyHostInput
                                        width: parent.width - proxyPortInput.width - 8
                                        placeholder: "127.0.0.1"
                                    }
                                    InputField {
                                        id: proxyPortInput
                                        width: 100
                                        placeholder: "7897"
                                        numericOnly: true
                                    }
                                }
                            }
                        }
                        Column {
                            width: parent.width
                            spacing: 4
                            Text {
                                text: "绕过列表（逗号或分号分隔）"
                                color: Expressive.contentVariant
                                font.family: Expressive.fontFamily
                                font.pixelSize: 12
                            }
                            InputField {
                                id: proxyBypassInput
                                width: parent.width
                                placeholder: "localhost,127.0.0.1"
                            }
                        }
                    }
                }

                Text {
                    visible: page.proxyError.length > 0
                    leftPadding: 8
                    bottomPadding: 2
                    text: page.proxyError
                    color: Expressive.error
                    font.family: Expressive.fontFamily
                    font.pixelSize: 13
                }

                Rectangle {
                    visible: browser ? browser.proxyRestartPending : false
                    x: 8
                    width: parent.width - 16
                    height: 40
                    radius: Expressive.shapeMd
                    color: Expressive.tertiaryContainer

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        anchors.leftMargin: 12
                        text: "代理设置已保存，重启 Breezer 后生效"
                        color: Expressive.contentTertiaryContainer
                        font.family: Expressive.fontFamily
                        font.pixelSize: 13
                    }
                }

                Item {
                    width: parent.width
                    height: 48

                    PrimaryButton {
                        anchors.left: parent.left
                        anchors.leftMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: "保存代理设置"
                        onClicked: {
                            var r = browser.saveProxySettings(page.proxyModeDraft,
                                                              proxyHostInput.text,
                                                              parseInt(proxyPortInput.text) || 0,
                                                              proxyBypassInput.text)
                            page.proxyError = r.ok ? "" : (r.error || "保存失败")
                        }
                    }
                }
                Text {
                    width: parent.width
                    leftPadding: 8
                    bottomPadding: 8
                    text: "说明：代理不可达时页面显示代理错误页，不会自动改为直连；下载失败会报告代理错误。"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    Connections {
        target: browser
        function onPathPicked(path, directory) {
            if (ruleDialog.visible)
                targetInput.text = path
        }
    }

    // ---- rule editor dialog ----
    Window {
        id: ruleDialog
        objectName: "ruleDialog"
        flags: Qt.Dialog | Qt.FramelessWindowHint | Qt.NoDropShadowWindowHint
        transientParent: page.Window.window
        color: "transparent"
        width: 520
        height: dialogCol.implicitHeight + 40
        visible: false
        onVisibleChanged: if (visible) rulePop.start()
        PopFade {
            id: rulePop
            target: ruleCard
            reduced: browser ? browser.reducedMotion : false
            duration: 160
        }

        property string editingId: ""
        property bool editingEnabled: true
        property string matchType: "host"
        property string scopeType: "document"
        property string actionType: "block"
        property string errorText: ""

        function openFor(rule) {
            editingId = rule ? rule.id : ""
            editingEnabled = rule ? rule.enabled : true
            matchType = rule ? rule.match : "host"
            scopeType = rule ? rule.scope : "document"
            actionType = rule ? rule.action : "block"
            patternInput.text = rule ? rule.pattern : ""
            targetInput.text = rule ? rule.target : ""
            fallbackInput.text = rule ? (rule.fallback || "index.html") : "index.html"
            errorText = ""
            visible = true
            requestActivate()
            Qt.callLater(function() {
                var pw = page.Window.window
                if (pw) {
                    x = pw.x + Math.round((pw.width - width) / 2)
                    y = pw.y + Math.round((pw.height - height) / 2) - 30
                }
                patternInput.forceActiveFocus()
            })
        }

        Shortcut {
            sequence: "Esc"
            onActivated: ruleDialog.visible = false
        }

        Rectangle {
            id: ruleCard
            anchors.fill: parent
            radius: Expressive.shapeXl
            color: Expressive.surfaceContainer
            border.width: 1
            border.color: Expressive.glassBorder

            Column {
                id: dialogCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 20
                spacing: 10

                Text {
                    text: ruleDialog.editingId.length > 0 ? "编辑规则" : "新建规则"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: 16
                    font.weight: Font.Medium
                }

                Text {
                    text: "匹配类型"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                }
                Flow {
                    width: parent.width
                    spacing: 6
                    SegButton {
                        text: "主机"
                        active: ruleDialog.matchType === "host"
                        onClicked: ruleDialog.matchType = "host"
                    }
                    SegButton {
                        text: "主机后缀"
                        active: ruleDialog.matchType === "hostSuffix"
                        onClicked: ruleDialog.matchType = "hostSuffix"
                    }
                    SegButton {
                        text: "关键字"
                        active: ruleDialog.matchType === "keyword"
                        onClicked: ruleDialog.matchType = "keyword"
                    }
                    SegButton {
                        text: "Glob"
                        active: ruleDialog.matchType === "glob"
                        onClicked: ruleDialog.matchType = "glob"
                    }
                    SegButton {
                        text: "正则"
                        active: ruleDialog.matchType === "regex"
                        onClicked: ruleDialog.matchType = "regex"
                    }
                }

                Text {
                    text: "模式"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                }
                InputField {
                    id: patternInput
                    width: parent.width
                    placeholder: ruleDialog.matchType === "host" ? "example.com"
                               : ruleDialog.matchType === "hostSuffix" ? "example.com"
                               : ruleDialog.matchType === "keyword" ? "ads"
                               : ruleDialog.matchType === "glob" ? "https://*.example.com/*"
                               : "https://.*\\.example\\.com/.*"
                    onTextChangedByUser: ruleDialog.errorText = ""
                }

                Text {
                    text: "作用域"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                }
                Row {
                    spacing: 6
                    SegButton {
                        text: "主文档"
                        active: ruleDialog.scopeType === "document"
                        onClicked: ruleDialog.scopeType = "document"
                    }
                    SegButton {
                        text: "子资源"
                        active: ruleDialog.scopeType === "subresource"
                        onClicked: ruleDialog.scopeType = "subresource"
                    }
                    SegButton {
                        text: "全部"
                        active: ruleDialog.scopeType === "all"
                        onClicked: ruleDialog.scopeType = "all"
                    }
                }

                Text {
                    text: "动作"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                }
                Flow {
                    width: parent.width
                    spacing: 6
                    SegButton {
                        text: "本地站点"
                        active: ruleDialog.actionType === "localSite"
                        onClicked: ruleDialog.actionType = "localSite"
                    }
                    SegButton {
                        text: "本地页面"
                        active: ruleDialog.actionType === "localPage"
                        onClicked: ruleDialog.actionType = "localPage"
                    }
                    SegButton {
                        text: "屏蔽"
                        active: ruleDialog.actionType === "block"
                        onClicked: ruleDialog.actionType = "block"
                    }
                    SegButton {
                        text: "重定向"
                        active: ruleDialog.actionType === "redirect"
                        onClicked: ruleDialog.actionType = "redirect"
                    }
                }
                Text {
                    width: parent.width
                    text: ruleDialog.actionType === "block"
                          ? "主文档命中时显示 Breezer 风格屏蔽页；子资源命中返回 403。"
                          : ruleDialog.actionType === "localSite"
                            ? "把匹配主机的请求映射到本地目录；保留原 URL/origin，支持 Range 与 fallback 回退。"
                            : ruleDialog.actionType === "localPage"
                              ? "对命中请求返回指定 HTML；支持 {{HOST}} / {{URL}} / {{RULE}} 占位符。"
                              : "仅对主文档生效：取消导航并跳转到目标 URL（支持占位符）。"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }

                Column {
                    width: parent.width
                    spacing: 4
                    visible: ruleDialog.actionType !== "block"

                    Text {
                        text: ruleDialog.actionType === "localSite" ? "目标目录"
                              : ruleDialog.actionType === "localPage" ? "目标 HTML 文件"
                              : "目标 URL"
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: 12
                    }
                    Row {
                        width: parent.width
                        spacing: 8
                        InputField {
                            id: targetInput
                            width: ruleDialog.actionType === "redirect"
                                   ? parent.width
                                   : parent.width - pickButton.width - 8
                            placeholder: ruleDialog.actionType === "localSite" ? "D:/sites/example"
                                       : ruleDialog.actionType === "localPage" ? "D:/pages/blocked.html"
                                       : "https://example.com/{{URL}}"
                            onTextChangedByUser: ruleDialog.errorText = ""
                        }
                        SecondaryButton {
                            id: pickButton
                            visible: ruleDialog.actionType !== "redirect"
                            text: ruleDialog.actionType === "localSite" ? "选择目录…" : "选择文件…"
                            onClicked: browser.pickPathAsync(ruleDialog.actionType === "localSite",
                                                             targetInput.text)
                        }
                    }
                }

                Column {
                    width: parent.width
                    spacing: 4
                    visible: ruleDialog.actionType === "localSite"
                    Text {
                        text: "回退文件（无扩展名路径找不到时）"
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: 12
                    }
                    InputField {
                        id: fallbackInput
                        width: parent.width
                        placeholder: "index.html"
                        onTextChangedByUser: ruleDialog.errorText = ""
                    }
                }

                Text {
                    visible: ruleDialog.errorText.length > 0
                    width: parent.width
                    text: ruleDialog.errorText
                    color: Expressive.error
                    font.family: Expressive.fontFamily
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                }

                Row {
                    anchors.right: parent.right
                    spacing: 8
                    SecondaryButton {
                        text: "取消"
                        onClicked: ruleDialog.visible = false
                    }
                    PrimaryButton {
                        text: "保存"
                        onClicked: {
                            var res = browser.saveRule({
                                "id": ruleDialog.editingId,
                                "enabled": ruleDialog.editingEnabled,
                                "match": ruleDialog.matchType,
                                "pattern": patternInput.text,
                                "scope": ruleDialog.scopeType,
                                "action": ruleDialog.actionType,
                                "target": targetInput.text,
                                "fallback": fallbackInput.text
                            })
                            if (res.ok)
                                ruleDialog.visible = false
                            else
                                ruleDialog.errorText = res.error || "保存失败"
                        }
                    }
                }
            }
        }
    }

    // ---- shared bits ----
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
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
        }
    }

    component ToggleSwitch: Rectangle {
        property bool checked: false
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

    component InputField: Rectangle {
        id: field
        property string text: ""
        property string placeholder: ""
        property bool numericOnly: false
        signal submitted()
        signal textChangedByUser()
        height: 40
        radius: Expressive.shapeLg
        color: Expressive.surfaceContainerHigh
        border.width: input.activeFocus ? 2 : 1
        border.color: input.activeFocus ? Expressive.primary : Expressive.outlineVariant

        onTextChanged: {
            if (input.text !== text)
                input.text = text
        }

        TextInput {
            id: input
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            verticalAlignment: TextInput.AlignVCenter
            color: Expressive.content
            selectionColor: Expressive.primaryContainer
            selectedTextColor: Expressive.contentPrimaryContainer
            font.family: Expressive.fontFamily
            font.pixelSize: 14
            clip: true
            validator: field.numericOnly ? intValidator : null
            onTextEdited: {
                field.text = text
                field.textChangedByUser()
            }
            onAccepted: field.submitted()
        }
        Text {
            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            visible: input.text.length === 0 && !input.activeFocus
            text: field.placeholder
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 14
        }
        IntValidator {
            id: intValidator
            bottom: 0
            top: 65535
        }
    }

    component PrimaryButton: Rectangle {
        property string text: ""
        signal clicked()
        implicitWidth: btnLabel.implicitWidth + 32
        height: 36
        radius: Expressive.shapeLg
        color: btnArea.containsMouse ? Expressive.primary : Expressive.primaryContainer

        Text {
            id: btnLabel
            anchors.centerIn: parent
            text: parent.text
            color: Expressive.contentPrimaryContainer
            font.family: Expressive.fontFamily
            font.pixelSize: 13
            font.weight: Font.Medium
        }
        MouseArea {
            id: btnArea
            anchors.fill: parent
            hoverEnabled: true
            onClicked: parent.clicked()
        }
    }

    component SecondaryButton: Rectangle {
        property string text: ""
        signal clicked()
        implicitWidth: btn2Label.implicitWidth + 24
        height: 36
        radius: Expressive.shapeLg
        color: btn2Area.containsMouse ? Expressive.surfaceContainerHighest : Expressive.surfaceContainerHigh
        border.width: 1
        border.color: Expressive.outlineVariant

        Text {
            id: btn2Label
            anchors.centerIn: parent
            text: parent.text
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 13
        }
        MouseArea {
            id: btn2Area
            anchors.fill: parent
            hoverEnabled: true
            onClicked: parent.clicked()
        }
    }

    component TextButton: Item {
        property string text: ""
        signal clicked()
        width: tbLabel.implicitWidth + 16
        height: 28
        Text {
            id: tbLabel
            anchors.centerIn: parent
            text: parent.text
            color: tbArea.containsMouse ? Expressive.primary : Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 12
            font.weight: Font.Medium
        }
        MouseArea {
            id: tbArea
            anchors.fill: parent
            hoverEnabled: true
            onClicked: parent.clicked()
        }
    }

    component Chip: Rectangle {
        property string text: ""
        property bool accent: false
        width: chipLabel.implicitWidth + 14
        height: 22
        radius: Expressive.shapeSm
        color: accent ? Expressive.secondaryContainer : Expressive.surfaceContainerHigh

        Text {
            id: chipLabel
            anchors.centerIn: parent
            text: parent.text
            color: parent.accent ? Expressive.contentSecondaryContainer : Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 11
            font.weight: Font.Medium
        }
    }

    component IconButton: Rectangle {
        property string glyph: ""
        property real enabledOpacity: 1.0
        signal clicked()
        width: 30
        height: 30
        radius: Expressive.shapeSm
        color: iconArea.containsMouse ? Expressive.hover : "transparent"
        opacity: enabledOpacity

        Text {
            anchors.centerIn: parent
            text: parent.glyph
            color: Expressive.contentVariant
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 14
        }
        MouseArea {
            id: iconArea
            anchors.fill: parent
            hoverEnabled: true
            onClicked: parent.clicked()
        }
    }
}
