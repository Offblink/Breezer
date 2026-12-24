import QtQuick
import TenderBrowser

Item {
    id: page
    objectName: "viewSourcePage"
    anchors.fill: parent

    readonly property var lines: (browser ? browser.viewSourceText : "").split("\n")

    Rectangle {
        anchors.fill: parent
        color: Expressive.surface
    }

    Column {
        anchors.fill: parent

        Item {
            width: parent.width
            height: 76

            Column {
                anchors.left: parent.left
                anchors.leftMargin: 24
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2

                Text {
                    text: "网页源代码"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: 24
                    font.weight: Font.Normal
                }
                Text {
                    width: Math.min(page.width - 200, implicitWidth)
                    text: browser ? browser.viewSourceUrl : ""
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                    elide: Text.ElideMiddle
                }
            }

            Rectangle {
                anchors.right: parent.right
                anchors.rightMargin: 24
                anchors.verticalCenter: parent.verticalCenter
                width: copyLabel.implicitWidth + 28
                height: 36
                radius: Expressive.shapeLg
                color: copyArea.containsMouse ? Expressive.surfaceContainerHighest
                                             : Expressive.secondaryContainer
                Text {
                    id: copyLabel
                    anchors.centerIn: parent
                    text: "复制全部"
                    color: Expressive.contentSecondaryContainer
                    font.family: Expressive.fontFamily
                    font.pixelSize: 13
                    font.weight: Font.Medium
                }
                MouseArea {
                    id: copyArea
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: browser.copySourceText()
                }
            }
        }

        Rectangle {
            width: parent.width
            height: 1
            color: Expressive.outlineVariant
        }

        ListView {
            id: sourceList
            width: parent.width
            height: parent.height - 77
            clip: true
            model: page.lines
            boundsBehavior: Flickable.StopAtBounds

            delegate: Row {
                width: Math.max(sourceList.width, lineText.implicitWidth + 76)
                height: 20

                Text {
                    width: 48
                    anchors.verticalCenter: parent.verticalCenter
                    horizontalAlignment: Text.AlignRight
                    text: index + 1
                    color: Expressive.contentVariant
                    font.family: "Consolas"
                    font.pixelSize: 12
                }
                Item { width: 12; height: 1 }
                Text {
                    id: lineText
                    anchors.verticalCenter: parent.verticalCenter
                    text: modelData
                    textFormat: Text.PlainText
                    color: Expressive.content
                    font.family: "Consolas"
                    font.pixelSize: 12
                    wrapMode: Text.NoWrap
                }
            }
        }
    }
}
