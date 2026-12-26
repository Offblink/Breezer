import QtQuick
import Breezer

Item {
    id: page
    objectName: "bookmarksPage"
    anchors.fill: parent

    readonly property var source: browser ? browser.allBookmarks : []
    readonly property int contentX: Math.max(24, Math.round((width - 880) / 2))
    readonly property int contentW: Math.min(880, width - 48)
    property var rows: []
    property bool filteredEmpty: false

    Component.onCompleted: rebuild()
    Connections {
        target: browser
        function onBookmarksChanged() { page.rebuild() }
    }

    function rebuild() {
        var src = browser ? browser.allBookmarks : []
        var q = searchInput.text.trim().toLowerCase()
        var out = []
        for (var i = 0; i < src.length; ++i) {
            var it = src[i]
            var title = it.title || it.url || ""
            var url = it.url || ""
            if (q.length > 0 && title.toLowerCase().indexOf(q) < 0
                && url.toLowerCase().indexOf(q) < 0
                && (it.folderName || "").toLowerCase().indexOf(q) < 0)
                continue
            var host = it.host || ""
            out.push({
                "id": it.id,
                "title": title,
                "url": url,
                "host": host,
                "folderName": it.folderName || "书签栏",
                "favicon": it.favicon || "",
                "letter": host.length > 0 ? host.charAt(0).toUpperCase() : "书"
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
        x: 32
        y: 32
        width: page.width - 64
        height: 64

        Column {
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            Text {
                text: "书签"
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 32
                font.weight: Font.Normal
            }
            Text {
                text: (browser ? browser.allBookmarks.length : 0) + " 个书签 · 搜索、编辑、打开或删除"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 13
            }
        }

        PrimaryButton {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: "添加书签"
            onClicked: browser.newBookmark()
        }
    }

    InternalNav {
        x: 32
        y: 100
        width: page.width - 64
        current: "bookmarks"
    }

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
            text: "搜索书签"
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 14
        }
    }

    Column {
        visible: page.source.length === 0
        anchors.centerIn: parent
        anchors.verticalCenterOffset: 40
        spacing: 8
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "\uE734"
            color: Expressive.withAlpha(Expressive.contentVariant, 0.3)
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 40
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "还没有书签"
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 22
            font.weight: Font.Medium
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "在网页上按 Ctrl+D，或点击右上角「添加书签」"
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 14
        }
    }
    Text {
        visible: page.filteredEmpty
        anchors.centerIn: parent
        anchors.verticalCenterOffset: 40
        text: "没有匹配的书签"
        color: Expressive.contentVariant
        font.family: Expressive.fontFamily
        font.pixelSize: 16
    }

    ListView {
        id: bookmarkList
        visible: page.rows.length > 0
        x: page.contentX
        y: searchBox.y + searchBox.height + 12
        width: page.contentW
        height: page.height - y - 24
        clip: true
        model: page.rows
        boundsBehavior: Flickable.StopAtBounds
        spacing: 2

        delegate: Rectangle {
            width: bookmarkList.width
            height: 56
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
                anchors.right: rowActions.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    width: parent.width
                    text: modelData.title
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: 15
                    elide: Text.ElideRight
                }
                Text {
                    width: parent.width
                    text: modelData.url
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                    elide: Text.ElideMiddle
                }
            }

            Row {
                id: rowActions
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                visible: rowMouse.containsMouse || editMouse.containsMouse || delMouse.containsMouse

                Rectangle {
                    width: folderText.implicitWidth + 16
                    height: 24
                    radius: Expressive.shapeSm
                    color: Expressive.secondaryContainer
                    Text {
                        id: folderText
                        anchors.centerIn: parent
                        text: modelData.folderName
                        color: Expressive.contentSecondaryContainer
                        font.family: Expressive.fontFamily
                        font.pixelSize: 11
                    }
                }

                Rectangle {
                    width: 32
                    height: 32
                    radius: Expressive.shapeFull
                    color: editMouse.containsMouse ? Expressive.hover : "transparent"
                    Text {
                        anchors.centerIn: parent
                        text: "\uE70F"
                        color: Expressive.contentVariant
                        font.family: "Segoe MDL2 Assets"
                        font.pixelSize: 12
                    }
                    MouseArea {
                        id: editMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: browser.openBookmarkEditor(modelData.id)
                    }
                }
                Rectangle {
                    width: 32
                    height: 32
                    radius: Expressive.shapeFull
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
                        onClicked: browser.deleteBookmark(modelData.id)
                    }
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

    component PrimaryButton: Rectangle {
        property string text: ""
        signal clicked()
        implicitWidth: label.implicitWidth + 28
        height: 36
        radius: Expressive.shapeLg
        color: btnMouse.containsMouse ? Expressive.primary : Expressive.primaryContainer
        Text {
            id: label
            anchors.centerIn: parent
            text: parent.text
            color: Expressive.contentPrimaryContainer
            font.family: Expressive.fontFamily
            font.pixelSize: 13
            font.weight: Font.Medium
        }
        MouseArea {
            id: btnMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: parent.clicked()
        }
    }
}
