import QtQuick
import TenderBrowser

Item {
    id: page
    objectName: "diagnosticsPage"
    anchors.fill: parent

    readonly property var diag: browser ? browser.diagnostics : ({})
    readonly property var results: diag.results ? diag.results : ({})
    readonly property bool ran: !!diag.ran
    readonly property bool missingMedia: ran
        && (results.msAvc === false || results.msAac === false || results.canMp4Aac === false)
    readonly property var codecs: [
        ["H.264 Baseline", "canMp4Avc"],
        ["H.264 High", "canMp4AvcHigh"],
        ["AAC LC", "canMp4Aac"],
        ["VP9", "canWebmVp9"],
        ["Opus", "canWebmOpus"],
        ["AV1", "canAv1"]
    ]
    readonly property var mseItems: [
        ["MSE H.264 Baseline", "msAvc"],
        ["MSE H.264 High", "msAvcHigh"],
        ["MSE AAC", "msAac"],
        ["MSE MP4 (H.264+AAC)", "msMp4"],
        ["MSE VP9", "msVp9"],
        ["MSE AV1", "msAv1"]
    ]
    readonly property var apiItems: [
        ["WebGL", "hasWebGL"],
        ["WebGL2", "hasWebGL2"],
        ["WebGPU", "hasWebGPU"],
        ["WebAssembly", "hasWasm"],
        ["Service Worker", "hasServiceWorker"],
        ["Cache Storage", "hasCaches"],
        ["IndexedDB", "hasIndexedDB"],
        ["WebRTC", "hasRTCPeerConnection"],
        ["Camera/Mic", "hasMediaDevices"],
        ["Screen Share", "hasGetDisplayMedia"],
        ["File System Access", "hasFileSystemAccess"],
        ["WebAuthn", "hasWebAuthn"],
        ["BroadcastChannel", "hasBroadcastChannel"],
        ["Secure Context", "secureContext"]
    ]

    function okValue(v) {
        if (v === true)
            return true
        if (typeof v === "string")
            return v.length > 0 && v !== "err"
        return false
    }

    Component.onCompleted: browser.runDiagnostics()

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
                        text: "诊断"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 32
                        font.weight: Font.Normal
                    }
                    Text {
                        text: "版本、引擎信息与 codec/API 自检"
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: 13
                    }
                }

                Row {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    ActionButton {
                        text: page.diag.running ? "自检中…" : "运行自检"
                        glyph: "\uE72C"
                        enabled: !page.diag.running
                        onClicked: browser.runDiagnostics()
                    }
                    ActionButton {
                        text: "复制报告"
                        glyph: "\uE8C8"
                        onClicked: browser.copyDiagnosticsReport()
                    }
                }
            }

            InternalNav {
                width: col.width
                current: "diagnostics"
            }

            // Missing codec warning
            Rectangle {
                visible: page.missingMedia
                width: col.width
                height: missingText.implicitHeight + 24
                radius: Expressive.shapeLg
                color: Expressive.withAlpha(Expressive.error, 0.16)
                border.width: 1
                border.color: Expressive.error
                Text {
                    id: missingText
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.margins: 12
                    text: "当前引擎缺少 H.264/AAC，B 站等站点无法播放。"
                    color: Expressive.error
                    font.family: Expressive.fontFamily
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                }
            }

            // ---- 信息 ----
            SectionCard {
                width: col.width
                title: "信息"

                InfoRow {
                    width: parent.width
                    label: "浏览器版本"
                    value: "TenderBrowser " + (page.diag.appVersion || "")
                }
                InfoRow {
                    width: parent.width
                    label: "WebView2 Runtime"
                    value: (page.diag.webView2Version || "").length > 0
                        ? page.diag.webView2Version : "检测中…"
                    mono: true
                }
                InfoRow {
                    width: parent.width
                    label: "Qt 版本"
                    value: page.diag.qtVersion || ""
                    mono: true
                }
                InfoRow {
                    width: parent.width
                    label: "配置目录"
                    value: page.diag.configDir || ""
                }
                InfoRow {
                    width: parent.width
                    label: "当前 UA"
                    value: page.diag.userAgent || (page.diag.running ? "检测中…" : "—")
                    mono: true
                }
            }

            // ---- 兼容能力 ----
            SectionCard {
                width: col.width
                title: "兼容能力" + (page.diag.timestamp ? " · " + page.diag.timestamp : "")

                Text {
                    visible: !page.ran && !page.diag.running
                    width: parent.width
                    height: 44
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: "点击「运行自检」检测 codec 与 API 支持"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 13
                }
                Text {
                    visible: page.diag.running
                    width: parent.width
                    height: 44
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: "正在运行自检…"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 13
                }

                // 编解码
                Text {
                    visible: page.ran
                    text: "编解码"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }
                Grid {
                    visible: page.ran
                    width: parent.width
                    columns: 2
                    columnSpacing: 16
                    rowSpacing: 2
                    Repeater {
                        model: page.codecs
                        delegate: CapRow {
                            width: (parent.width - 16) / 2
                            name: modelData[0]
                            ok: page.okValue(page.results[modelData[1]])
                        }
                    }
                }

                // MSE
                Text {
                    visible: page.ran
                    text: "流媒体（MSE）"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }
                Grid {
                    visible: page.ran
                    width: parent.width
                    columns: 2
                    columnSpacing: 16
                    rowSpacing: 2
                    Repeater {
                        model: page.mseItems
                        delegate: CapRow {
                            width: (parent.width - 16) / 2
                            name: modelData[0]
                            ok: page.okValue(page.results[modelData[1]])
                        }
                    }
                }

                // API
                Text {
                    visible: page.ran
                    text: "Web API"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }
                Grid {
                    visible: page.ran
                    width: parent.width
                    columns: 2
                    columnSpacing: 16
                    rowSpacing: 2
                    Repeater {
                        model: page.apiItems
                        delegate: CapRow {
                            width: (parent.width - 16) / 2
                            name: modelData[0]
                            ok: page.okValue(page.results[modelData[1]])
                        }
                    }
                }
            }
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
                spacing: 4
            }
        }
    }

    component InfoRow: Item {
        property string label: ""
        property string value: ""
        property bool mono: false
        height: 40

        Text {
            anchors.left: parent.left
            anchors.leftMargin: 4
            anchors.verticalCenter: parent.verticalCenter
            width: 150
            text: parent.label
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 13
        }
        Text {
            anchors.left: parent.left
            anchors.leftMargin: 160
            anchors.right: parent.right
            anchors.rightMargin: 4
            anchors.verticalCenter: parent.verticalCenter
            text: parent.value
            color: Expressive.content
            font.family: parent.mono ? "Consolas" : Expressive.fontFamily
            font.pixelSize: parent.mono ? 12 : 13
            elide: Text.ElideMiddle
        }
    }

    component CapRow: Item {
        property string name: ""
        property bool ok: false
        height: 30

        Text {
            anchors.left: parent.left
            anchors.leftMargin: 4
            anchors.verticalCenter: parent.verticalCenter
            text: parent.ok ? "\uE73E" : "\uE711"
            color: parent.ok ? Expressive.primary : Expressive.error
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 12
        }
        Text {
            anchors.left: parent.left
            anchors.leftMargin: 26
            anchors.right: parent.right
            anchors.rightMargin: 4
            anchors.verticalCenter: parent.verticalCenter
            text: parent.name
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 13
            elide: Text.ElideRight
        }
    }

    component ActionButton: Rectangle {
        property string text: ""
        property string glyph: ""
        property bool enabled: true
        signal clicked()
        implicitWidth: btnRow.implicitWidth + 24
        height: 34
        radius: Expressive.shapeFull
        opacity: enabled ? 1.0 : 0.4
        color: btnMouse.containsMouse && parent.enabled ? Expressive.surfaceContainerHighest
                                                         : Expressive.surfaceContainerHigh
        border.width: 1
        border.color: Expressive.outlineVariant

        Row {
            id: btnRow
            anchors.centerIn: parent
            spacing: 6
            Text {
                visible: parent.parent.glyph.length > 0
                anchors.verticalCenter: parent.verticalCenter
                text: parent.parent.glyph
                color: Expressive.contentVariant
                font.family: "Segoe MDL2 Assets"
                font.pixelSize: 13
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: parent.parent.text
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 13
            }
        }
        MouseArea {
            id: btnMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: parent.enabled
            onClicked: parent.clicked()
        }
    }
}
