import QtQuick
import TenderBrowser

Item {
    id: page
    objectName: "newTabPage"
    anchors.fill: parent

    Rectangle {
        anchors.fill: parent
        color: Expressive.surface
    }

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: -Math.round(page.height * 0.08)
        width: Math.min(640, page.width - 128)
        spacing: 12

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Tender"
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 32
            font.weight: Font.Medium
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "输入网址或搜索"
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 12
        }
        Item { width: 1; height: 6 }

        Rectangle {
            width: parent.width
            height: 52
            radius: Expressive.shapeLg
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

        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8

            QuickChip {
                text: "设置"
                glyph: "\uE713"
                onClicked: browser.openInternal("settings")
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
            spacing: 6
            Text {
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
            id: chipMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: parent.clicked()
        }
    }
}
