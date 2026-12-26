import QtQuick
import Breezer

Item {
    id: page
    objectName: "historyPage"
    anchors.fill: parent

    readonly property var source: browser ? browser.history : []
    readonly property int contentX: Math.max(24, Math.round((width - 880) / 2))
    readonly property int contentW: Math.min(880, width - 48)
    property var rows: []
    property bool clearConfirm: false
    property bool filteredEmpty: false

    Component.onCompleted: rebuild()
    Connections {
        target: browser
        function onHistoryStoreChanged() { page.rebuild() }
    }

    function pad(n) {
        return n < 10 ? "0" + n : String(n)
    }

    function rebuild() {
        var src = browser ? browser.history : []
        var q = searchInput.text.trim().toLowerCase()
        var out = []
        var lastGroup = ""
        var today = new Date()
        today.setHours(0, 0, 0, 0)
        var todayMs = today.getTime()
        for (var i = 0; i < src.length; ++i) {
            var it = src[i]
            var title = it.title || it.url || ""
            var url = it.url || ""
            var host = it.host || ""
            if (q.length > 0 && title.toLowerCase().indexOf(q) < 0
                && url.toLowerCase().indexOf(q) < 0 && host.toLowerCase().indexOf(q) < 0)
                continue
            var d = new Date(it.lastVisit || 0)
            var dayStart = new Date(d.getFullYear(), d.getMonth(), d.getDate()).getTime()
            var diffDays = Math.round((todayMs - dayStart) / 86400000)
            var label
            if (diffDays === 0)
                label = "今天"
            else if (diffDays === 1)
                label = "昨天"
            else
                label = d.getFullYear() + "-" + pad(d.getMonth() + 1) + "-" + pad(d.getDate())
            if (label !== lastGroup) {
                out.push({"type": "header", "label": label})
                lastGroup = label
            }
            out.push({
                "type": "item",
                "title": title,
                "url": url,
                "host": host,
                "favicon": it.favicon || "",
                "letter": host.length > 0 ? host.charAt(0).toUpperCase() : "·",
                "time": pad(d.getHours()) + ":" + pad(d.getMinutes()),
                "visits": it.visitCount || 1
            })
        }
        filteredEmpty = out.length === 0 && src.length > 0
        rows = out
    }

    Rectangle {
        anchors.fill: parent
        color: Expressive.surface
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: searchInput.focus = false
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
                text: "历史"
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 32
                font.weight: Font.Normal
            }
            Text {
                text: "搜索、按天分组、删除单条或清空"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 13
            }
        }

        ActionButton {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            visible: page.source.length > 0
            text: "清空历史"
            glyph: "\uE74D"
            danger: true
            onClicked: page.clearConfirm = true
        }
    }

    InternalNav {
        x: page.contentX
        y: 100
        width: page.contentW
        current: "history"
    }

    // Search box
    Rectangle {
        id: searchBox
        x: page.contentX
        y: 148
        width: page.contentW
        height: 40
        radius: Expressive.shapeLg
        color: Expressive.surfaceContainerHigh
        border.width: searchInput.activeFocus ? 2 : 1
        border.color: searchInput.activeFocus ? Expressive.accentColor : Expressive.outlineVariant

        Text {
            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            text: "\uE721"
            color: Expressive.contentVariant
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 14
        }
        TextInput {
            id: searchInput
            anchors.left: parent.left
            anchors.leftMargin: 38
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            verticalAlignment: TextInput.AlignVCenter
            color: Expressive.content
            selectionColor: Expressive.primaryContainer
            selectedTextColor: Expressive.contentPrimaryContainer
            font.family: Expressive.fontFamily
            font.pixelSize: 14
            clip: true
            onTextEdited: page.rebuild()
            Keys.onEscapePressed: {
                text = ""
                page.rebuild()
                focus = false
            }
        }
        Text {
            visible: searchInput.text.length === 0
            anchors.left: searchInput.left
            anchors.verticalCenter: parent.verticalCenter
            text: "搜索历史记录"
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 14
        }
    }

    // Empty states
    Column {
        visible: page.source.length === 0
        anchors.centerIn: parent
        anchors.verticalCenterOffset: 40
        spacing: 8
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "\uE81C"
            color: Expressive.withAlpha(Expressive.contentVariant, 0.3)
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 40
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "还没有历史记录"
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 22
            font.weight: Font.Medium
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "浏览网页后，访问记录会显示在这里"
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 14
        }
    }
    Text {
        visible: page.filteredEmpty
        anchors.centerIn: parent
        anchors.verticalCenterOffset: 40
        text: "没有匹配的历史记录"
        color: Expressive.contentVariant
        font.family: Expressive.fontFamily
        font.pixelSize: 16
    }

    ListView {
        id: historyList
        visible: page.rows.length > 0
        x: page.contentX
        y: searchBox.y + searchBox.height + 12
        width: page.contentW
        height: page.height - y - 24
        clip: true
        model: page.rows
        boundsBehavior: Flickable.StopAtBounds

        delegate: Item {
            width: historyList.width
            height: modelData.type === "header" ? 34 : 56

            // ---- day group header ----
            Text {
                visible: modelData.type === "header"
                anchors.left: parent.left
                anchors.leftMargin: 4
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 6
                text: modelData.type === "header" ? modelData.label : ""
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 13
                font.weight: Font.Medium
            }

            // ---- row ----
            Rectangle {
                visible: modelData.type === "item"
                anchors.fill: parent
                radius: Expressive.shapeMd
                color: rowMouse.containsMouse ? Expressive.hover : "transparent"

                FaviconBadge {
                    id: fav
                    anchors.left: parent.left
                    anchors.leftMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    size: 20
                    source: modelData.favicon || ""
                    label: modelData.letter || ""
                }

                Column {
                    anchors.left: fav.right
                    anchors.leftMargin: 12
                    anchors.right: delBtn.left
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text {
                        width: parent.width
                        text: modelData.title || ""
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 15
                        elide: Text.ElideRight
                    }
                    Text {
                        width: parent.width
                        text: (modelData.host && modelData.host.length > 0 ? modelData.host : modelData.url)
                              + (modelData.visits > 1 ? " · 访问 " + modelData.visits + " 次" : "")
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                }

                Text {
                    anchors.right: delBtn.left
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !rowMouse.containsMouse
                    text: modelData.time || ""
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                }

                Rectangle {
                    id: delBtn
                    anchors.right: parent.right
                    anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    width: 32
                    height: 32
                    radius: Expressive.shapeFull
                    visible: rowMouse.containsMouse || delMouse.containsMouse
                    color: delMouse.containsMouse ? Expressive.error : "transparent"
                    Text {
                        anchors.centerIn: parent
                        text: "\uE74D"
                        color: delMouse.containsMouse ? Expressive.contentError : Expressive.contentVariant
                        font.family: "Segoe MDL2 Assets"
                        font.pixelSize: 12
                    }
                    MouseArea {
                        id: delMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: browser.removeHistory(modelData.url)
                    }
                }

                MouseArea {
                    id: rowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                    z: -1
                    onClicked: (mouse) => {
                        if (mouse.button === Qt.MiddleButton)
                            browser.newTab(modelData.url)
                        else
                            browser.openUrl(modelData.url)
                    }
                }
            }
        }
    }

    // Confirm clear dialog (page overlay)
    Rectangle {
        id: clearConfirmOverlay
        visible: page.clearConfirm
        anchors.fill: parent
        z: 100
        color: Expressive.scrim
        onVisibleChanged: if (visible) clearConfirmPop.start()
        ParallelAnimation {
            id: clearConfirmPop
            NumberAnimation {
                target: clearConfirmOverlay
                property: "opacity"
                from: 0
                to: 1
                duration: browser && browser.reducedMotion ? 1 : 160
                easing.type: Easing.OutCubic
            }
            NumberAnimation {
                target: clearConfirmCard
                property: "scale"
                from: 0.94
                to: 1
                duration: browser && browser.reducedMotion ? 1 : 180
                easing.type: Easing.OutCubic
            }
        }

        MouseArea {
            anchors.fill: parent
            onClicked: page.clearConfirm = false
        }

        Rectangle {
            id: clearConfirmCard
            width: 360
            height: confirmCol.implicitHeight + 44
            anchors.centerIn: parent
            radius: Expressive.shapeXl
            color: Expressive.surfaceContainer
            border.width: 1
            border.color: Expressive.glassBorder

            Column {
                id: confirmCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 22
                spacing: 12

                Text {
                    text: "清空全部历史记录？"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: 16
                    font.weight: Font.Medium
                }
                Text {
                    width: parent.width
                    text: "所有浏览记录将被删除，书签、下载与 Cookie 不受影响。"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                }
                Row {
                    width: parent.width
                    spacing: 8
                    layoutDirection: Qt.RightToLeft

                    Rectangle {
                        width: 84
                        height: 36
                        radius: Expressive.shapeLg
                        color: Expressive.error
                        Text {
                            anchors.centerIn: parent
                            text: "清空"
                            color: Expressive.contentError
                            font.family: Expressive.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Medium
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                page.clearConfirm = false
                                browser.clearHistory()
                            }
                        }
                    }
                    Rectangle {
                        width: 72
                        height: 36
                        radius: Expressive.shapeLg
                        color: cancelConfirmMouse.containsMouse ? Expressive.hover : "transparent"
                        Text {
                            anchors.centerIn: parent
                            text: "取消"
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: 13
                        }
                        MouseArea {
                            id: cancelConfirmMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: page.clearConfirm = false
                        }
                    }
                }
            }
        }
    }

    component ActionButton: Rectangle {
        property string text: ""
        property string glyph: ""
        property bool danger: false
        signal clicked()
        implicitWidth: btnRow.implicitWidth + 24
        height: 34
        radius: Expressive.shapeFull
        color: btnMouse.containsMouse
            ? (danger ? Expressive.error : Expressive.surfaceContainerHighest)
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
                color: btnMouse.containsMouse && parent.parent.danger
                    ? Expressive.contentError : Expressive.contentVariant
                font.family: "Segoe MDL2 Assets"
                font.pixelSize: 13
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: parent.parent.text
                color: btnMouse.containsMouse && parent.parent.danger
                    ? Expressive.contentError : Expressive.content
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
