import QtQuick
import Breezer

Item {
    id: page
    objectName: "errorPage"
    anchors.fill: parent

    Rectangle {
        anchors.fill: parent
        color: Expressive.surface
    }

    Column {
        anchors.centerIn: parent
        width: Math.min(640, parent.width - 64)
        spacing: 16

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: browser && browser.errorCrashed ? "\uE7BA" : "\uE783"
            color: Expressive.error
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 44
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: browser ? browser.errorTitle : "无法访问此网站"
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 28
            font.weight: Font.Normal
            wrapMode: Text.Wrap
        }
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(parent.width, errUrl.implicitWidth + 24)
            height: 28
            radius: Expressive.shapeSm
            color: Expressive.surfaceContainerHigh
            Text {
                id: errUrl
                anchors.centerIn: parent
                width: Math.min(implicitWidth, page.width - 120)
                text: browser ? browser.errorUrl : ""
                elide: Text.ElideMiddle
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 12
            }
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: browser ? browser.errorDetail : ""
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 14
            wrapMode: Text.Wrap
        }
        Text {
            visible: browser && browser.errorIsProxy
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: "如果正在使用代理，请确认代理服务器地址与端口可用；本浏览器不会自动改为直连。"
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 13
            wrapMode: Text.Wrap
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8

            ErrorBtn {
                text: "重试"
                primary: true
                onClicked: browser.retryError()
            }
            ErrorBtn {
                text: "返回"
                onClicked: browser.errorGoBack()
            }
            ErrorBtn {
                text: "用 Edge 打开"
                onClicked: browser.openInEdge("")
            }
            ErrorBtn {
                text: "改代理设置"
                visible: browser && browser.errorIsProxy
                onClicked: browser.openInternal("routing")
            }
            ErrorBtn {
                text: "切直连"
                visible: browser && browser.errorIsProxy
                onClicked: browser.switchToDirectProxy()
            }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: browser && browser.errorCode > 0
            text: "错误码 " + (browser ? browser.errorCode : 0)
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 12
        }
    }

    component ErrorBtn: Rectangle {
        property string text: ""
        property bool primary: false
        signal clicked()
        width: btnLabel.implicitWidth + 32
        height: 40
        radius: Expressive.shapeLg
        color: primary
            ? (btnArea.containsMouse ? Expressive.primary : Expressive.primaryContainer)
            : (btnArea.containsMouse ? Expressive.hover : "transparent")
        border.width: primary ? 0 : 1
        border.color: Expressive.outlineVariant
        Text {
            id: btnLabel
            anchors.centerIn: parent
            text: parent.text
            color: parent.primary
                ? (btnArea.containsMouse ? Expressive.contentPrimary : Expressive.contentPrimaryContainer)
                : Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 14
            font.weight: parent.primary ? Font.Medium : Font.Normal
        }
        MouseArea {
            id: btnArea
            anchors.fill: parent
            hoverEnabled: true
            onClicked: parent.clicked()
        }
    }
}
