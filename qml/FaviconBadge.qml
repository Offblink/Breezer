import QtQuick
import TenderBrowser

// Site favicon with a letter-block fallback (tabs, history, bookmarks, top sites).
Item {
    id: badge
    property string source: ""
    property string label: ""
    property int size: 16
    width: size
    height: size

    Rectangle {
        anchors.fill: parent
        radius: Expressive.shapeXs
        color: Expressive.secondaryContainer
        visible: favImage.status !== Image.Ready

        Text {
            anchors.centerIn: parent
            text: badge.label.length > 0 ? badge.label.toUpperCase() : "·"
            color: Expressive.contentSecondaryContainer
            font.family: Expressive.fontFamily
            font.pixelSize: Math.max(9, Math.round(badge.size * 0.5))
            font.weight: Font.DemiBold
        }
    }

    Image {
        id: favImage
        anchors.fill: parent
        source: badge.source || ""
        sourceSize.width: badge.size * 2
        sourceSize.height: badge.size * 2
        fillMode: Image.PreserveAspectFit
        smooth: true
        asynchronous: true
        visible: status === Image.Ready
    }
}
