import QtQuick
import TenderBrowser

Item {
    id: nav
    objectName: "internalNav"
    property string current: ""
    readonly property var pages: [
        {"id": "settings", "label": "设置"},
        {"id": "history", "label": "历史"},
        {"id": "bookmarks", "label": "书签"},
        {"id": "downloads", "label": "下载"},
        {"id": "routing", "label": "路由"},
        {"id": "diagnostics", "label": "诊断"}
    ]
    height: 36

    Flickable {
        anchors.fill: parent
        contentWidth: navRow.width
        contentHeight: height
        clip: true
        interactive: contentWidth > width
        boundsBehavior: Flickable.StopAtBounds

        Row {
            id: navRow
            spacing: 6
            Repeater {
                model: nav.pages
                delegate: Rectangle {
                    width: chipText.implicitWidth + 28
                    height: 34
                    radius: Expressive.shapeFull
                    color: nav.current === modelData.id
                        ? Expressive.primaryContainer
                        : (chipMouse.containsMouse ? Expressive.hover : "transparent")

                    Text {
                        id: chipText
                        anchors.centerIn: parent
                        text: modelData.label
                        color: nav.current === modelData.id
                            ? Expressive.contentPrimaryContainer
                            : Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: 13
                        font.weight: nav.current === modelData.id ? Font.Medium : Font.Normal
                    }
                    MouseArea {
                        id: chipMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: browser.openInternal(modelData.id)
                    }
                }
            }
        }
    }
}
