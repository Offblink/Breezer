import QtQuick
import Breezer

Item {
    id: page
    objectName: "downloadsPage"
    anchors.fill: parent

    readonly property var items: browser ? browser.downloads : []
    readonly property int contentX: Math.max(24, Math.round((width - 880) / 2))
    readonly property int contentW: Math.min(880, width - 48)

    Rectangle {
        anchors.fill: parent
        color: Expressive.surface
    }

    Item {
        id: header
        x: page.contentX
        y: 32
        width: page.contentW
        height: 64

        Column {
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            Text {
                text: "下载"
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 32
                font.weight: Font.Normal
            }
            Text {
                text: "进行中的任务与本次会话的下载记录"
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
                text: "打开文件夹"
                glyph: "\uE838"
                onClicked: browser.openDownloadFolder("")
            }
            ActionButton {
                text: "清除已完成"
                glyph: "\uE74D"
                visible: page.items.length > 0
                onClicked: browser.clearFinishedDownloads()
            }
        }
    }

    InternalNav {
        id: nav
        x: page.contentX
        y: header.y + header.height + 4
        width: page.contentW
        current: "downloads"
    }

    // Empty state
    Column {
        visible: page.items.length === 0
        anchors.centerIn: parent
        anchors.verticalCenterOffset: 60
        spacing: 8
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "\uE896"
            color: Expressive.withAlpha(Expressive.contentVariant, 0.3)
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 40
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "没有下载任务"
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 22
            font.weight: Font.Medium
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "在网页中点击下载链接后，任务会显示在这里"
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 14
        }
    }

    ListView {
        id: dlList
        visible: page.items.length > 0
        x: page.contentX
        y: nav.y + nav.height + 10
        width: page.contentW
        height: page.height - y - 24
        clip: true
        spacing: 8
        model: page.items

        delegate: Rectangle {
            width: dlList.width
            height: 76
            radius: Expressive.shapeLgInc
            color: Expressive.surfaceContainerLow
            border.width: 1
            border.color: dlDrag.dragging ? Expressive.primary : Expressive.outlineVariant

            DownloadDragArea {
                id: dlDrag
                anchors.fill: parent
                downloadKey: modelData.key
                downloadState: modelData.state
            }

            Rectangle {
                id: dlIcon
                width: 40
                height: 40
                radius: Expressive.shapeMd
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                color: Expressive.surfaceContainerHigh

                Text {
                    anchors.centerIn: parent
                    text: modelData.state === "done" ? "\uE73E"
                        : (modelData.state === "failed" ? "\uE783" : "\uE896")
                    color: modelData.state === "failed" ? Expressive.error
                         : (modelData.state === "done" ? Expressive.primary : Expressive.content)
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 16
                }
            }

            Column {
                id: dlInfo
                anchors.left: dlIcon.right
                anchors.leftMargin: 14
                anchors.right: dlActions.left
                anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                Text {
                    width: parent.width
                    text: modelData.name && modelData.name.length > 0 ? modelData.name : "下载文件"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: 15
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                }

                Text {
                    width: parent.width
                    text: {
                        var total = modelData.total || 0
                        var recv = modelData.received || 0
                        if (modelData.state === "done")
                            return "已完成 · " + formatSize(recv)
                        if (modelData.state === "failed")
                            return "失败" + (modelData.error && modelData.error.length > 0 ? " · " + modelData.error : "")
                        if (modelData.state === "canceled")
                            return "已取消"
                        if (modelData.state === "paused")
                            return "已暂停 · 已保存 " + formatSize(recv)
                                + (total > 0 ? " / " + formatSize(total) : "") + "（可续传）"
                        if (modelData.state === "queued")
                            return "排队中…" + (recv > 0 ? " · 已保存 " + formatSize(recv) : "")
                        var line = "正在下载 · " + formatSize(recv)
                            + (total > 0 ? " / " + formatSize(total) : "")
                        if (modelData.speed > 0)
                            line += " · " + formatSize(modelData.speed) + "/s"
                        if (modelData.streams > 0)
                            line += " · " + modelData.streams + " 流"
                        return line
                    }
                    color: modelData.state === "failed" ? Expressive.error : Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }

                Rectangle {
                    visible: modelData.state === "active" || modelData.state === "queued"
                        || modelData.state === "paused"
                    width: parent.width
                    height: 4
                    radius: Expressive.shapeFull
                    color: Expressive.surfaceContainerHighest

                    Rectangle {
                        width: {
                            var total = modelData.total || 0
                            var recv = modelData.received || 0
                            if (total <= 0)
                                return 0
                            return Math.max(0, Math.min(1, recv / total)) * parent.width
                        }
                        height: parent.height
                        radius: Expressive.shapeFull
                        color: modelData.state === "paused" ? Expressive.outline : Expressive.primary
                    }
                }
            }

            Row {
                id: dlActions
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                ActionButton {
                    visible: modelData.state === "active" || modelData.state === "queued"
                    text: "暂停"
                    glyph: "\uE769"
                    onClicked: browser.pauseDownload(modelData.key)
                }
                ActionButton {
                    visible: modelData.state === "paused"
                    text: "继续"
                    glyph: "\uE768"
                    onClicked: browser.resumeDownload(modelData.key)
                }
                ActionButton {
                    visible: modelData.state === "failed" || modelData.state === "canceled"
                    text: "重试"
                    glyph: "\uE72C"
                    onClicked: browser.retryDownload(modelData.key)
                }
                ActionButton {
                    visible: modelData.state === "active" || modelData.state === "queued"
                        || modelData.state === "paused"
                    text: "取消"
                    glyph: "\uE711"
                    onClicked: browser.cancelDownload(modelData.key)
                }
                ActionButton {
                    visible: modelData.state === "done"
                    text: "打开"
                    glyph: "\uE8A7"
                    onClicked: browser.openDownloadFile(modelData.path ? modelData.path : modelData.key)
                }
                ActionButton {
                    visible: modelData.state === "done" || modelData.state === "failed"
                    text: "打开所在文件夹"
                    glyph: "\uE838"
                    onClicked: browser.openDownloadFolder(modelData.path ? modelData.path : modelData.key)
                }
                ActionButton {
                    visible: modelData.state === "done" || modelData.state === "failed"
                        || modelData.state === "canceled"
                    text: "移除记录"
                    glyph: "\uE74D"
                    onClicked: browser.removeDownloadRecord(modelData.key)
                }
            }

            function formatSize(bytes) {
                if (bytes >= 1024 * 1024 * 1024)
                    return (bytes / (1024 * 1024 * 1024)).toFixed(2) + " GB"
                if (bytes >= 1024 * 1024)
                    return (bytes / (1024 * 1024)).toFixed(1) + " MB"
                if (bytes >= 1024)
                    return (bytes / 1024).toFixed(1) + " KB"
                return bytes + " B"
            }
        }
    }

    component ActionButton: Rectangle {
        property string text: ""
        property string glyph: ""
        signal clicked()
        implicitWidth: btnRow.implicitWidth + 24
        height: 34
        radius: Expressive.shapeFull
        color: btnMouse.containsMouse ? Expressive.surfaceContainerHighest : Expressive.surfaceContainerHigh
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
            onClicked: parent.clicked()
        }
    }
}
