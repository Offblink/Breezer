import QtQuick
import Breezer

Item {
    id: page
    objectName: "newTabPage"
    anchors.fill: parent

    readonly property var sites: browser ? browser.topSites : []

    Rectangle {
        anchors.fill: parent
        color: Expressive.surface
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: {
            newTabInput.focus = false
            if (browser)
                browser.dismissChrome()
        }
    }

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: -Math.round(page.height * 0.07)
        width: Math.min(680, page.width - 128)
        spacing: 10

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Breezer"
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 64
            font.weight: Font.DemiBold
            font.letterSpacing: -0.8
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "输入网址或搜索"
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 14
        }
        Item { width: 1; height: 10 }

        Rectangle {
            width: parent.width
            height: 56
            radius: Expressive.shapeLgInc
            color: Expressive.surfaceContainerHigh
            border.width: newTabInput.activeFocus ? 2 : 1
            border.color: newTabInput.activeFocus ? Expressive.primary : Expressive.outlineVariant

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                text: "\uE721"
                color: Expressive.contentVariant
                font.family: "Segoe MDL2 Assets"
                font.pixelSize: 16
            }
            TextInput {
                id: newTabInput
                anchors.left: parent.left
                anchors.leftMargin: 46
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                verticalAlignment: TextInput.AlignVCenter
                color: Expressive.content
                selectionColor: Expressive.primaryContainer
                selectedTextColor: Expressive.contentPrimaryContainer
                font.family: Expressive.fontFamily
                font.pixelSize: 16
                clip: true
                onAccepted: {
                    var t = text
                    text = ""
                    focus = false
                    browser.dismissChrome()
                    browser.navigateRequested(t)
                }
                Keys.onEscapePressed: {
                    text = ""
                    focus = false
                }
            }
            Text {
                visible: newTabInput.text.length === 0 && !newTabInput.activeFocus
                anchors.left: newTabInput.left
                anchors.verticalCenter: parent.verticalCenter
                text: "搜索或输入网址"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 16
            }
        }

        Item { width: 1; height: 4 }

        Text {
            visible: page.sites.length > 0
            anchors.horizontalCenter: parent.horizontalCenter
            text: "常用站点"
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 12
            font.weight: Font.Medium
        }

        Flickable {
            id: topSitesFlick
            visible: page.sites.length > 0
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width
            height: 84
            contentWidth: topSitesRow.implicitWidth
            contentHeight: height
            interactive: contentWidth > width
            boundsBehavior: Flickable.StopAtBounds
            clip: true

            Row {
                id: topSitesRow
                spacing: 8
                x: Math.max(0, (topSitesFlick.width - implicitWidth) / 2)

            Repeater {
                model: page.sites
                delegate: Rectangle {
                    id: topSiteTile
                    width: 104
                    height: 84
                    radius: Expressive.shapeLgInc
                    color: tileHover.hovered ? Expressive.surfaceContainerHighest
                                             : Expressive.surfaceContainerLow

                    // HoverHandler tracks the whole tile (including the delete
                    // button) so the corner button doesn't make hover flicker.
                    HoverHandler { id: tileHover }

                    FaviconBadge {
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.top: parent.top
                        anchors.topMargin: 14
                        size: 32
                        source: modelData.favicon || ""
                        label: modelData.host && modelData.host.length > 0
                            ? modelData.host.charAt(0) : "·"
                    }
                    Text {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 6
                        anchors.rightMargin: 6
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 10
                        horizontalAlignment: Text.AlignHCenter
                        text: modelData.title || modelData.host || ""
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                    MouseArea {
                        id: tileMouse
                        anchors.fill: parent
                        onClicked: browser.openUrl(modelData.url)
                    }
                    // Declared last so it sits above tileMouse and consumes the
                    // click entirely (no event passthrough to the tile).
                    Rectangle {
                        id: tileDeleteBtn
                        width: 22
                        height: 22
                        radius: Expressive.shapeFull
                        anchors.right: parent.right
                        anchors.rightMargin: 4
                        anchors.top: parent.top
                        anchors.topMargin: 4
                        z: 10
                        visible: tileHover.hovered || delHover.hovered
                        color: delHover.hovered ? Expressive.error : Expressive.surfaceContainerHigh

                        Text {
                            anchors.centerIn: parent
                            text: "\uE8BB"
                            color: delHover.hovered ? Expressive.contentError : Expressive.contentVariant
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 9
                        }
                        MouseArea {
                            id: tileDeleteMouse
                            anchors.fill: parent
                            acceptedButtons: Qt.LeftButton
                            hoverEnabled: true
                            onPressed: (mouse) => mouse.accepted = true
                            onClicked: (mouse) => {
                                mouse.accepted = true
                                browser.removeTopSite(modelData.host)
                            }
                        }
                        HoverHandler { id: delHover }
                    }
                }
            }
            }
        }

        Row {
            visible: page.sites.length === 0
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8

            QuickChip {
                text: "设置"
                glyph: "\uE713"
                onClicked: browser.openInternal("settings")
            }
            QuickChip {
                text: "历史"
                glyph: "\uE81C"
                onClicked: browser.openInternal("history")
            }
            QuickChip {
                text: "书签"
                glyph: "\uE734"
                onClicked: browser.openInternal("bookmarks")
            }
            QuickChip {
                text: "下载"
                glyph: "\uE896"
                onClicked: browser.openInternal("downloads")
            }
        }
    }

    component QuickChip: Rectangle {
        property string text: ""
        property string glyph: ""
        signal clicked()
        implicitWidth: chipRow.implicitWidth + 24
        height: 32
        radius: Expressive.shapeFull
        color: chipMouse.containsMouse ? Expressive.surfaceContainerHighest : Expressive.surfaceContainerLow

        Row {
            id: chipRow
            anchors.centerIn: parent
            height: 18
            spacing: 6
            Text {
                anchors.verticalCenter: parent.verticalCenter
                height: 18
                verticalAlignment: Text.AlignVCenter
                text: parent.parent.glyph
                color: Expressive.contentVariant
                font.family: "Segoe MDL2 Assets"
                font.pixelSize: 13
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                height: 18
                verticalAlignment: Text.AlignVCenter
                text: parent.parent.text
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 13
            }
        }
        MouseArea {
            id: chipMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: parent.clicked()
        }
    }
}
