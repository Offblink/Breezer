import QtQuick
import QtQuick.Window
import Breezer

// Site favicon with a letter-block fallback (tabs, history, bookmarks, top sites).
Item {
    id: badge
    property string source: ""
    property string label: ""
    property int size: 16
    // Favicon data URIs are pre-rounded in C++ (FaviconFetcher:
    // roundFaviconCorners, radius = 25% of the shorter edge) so the displayed
    // image keeps the full-resolution decoding pipeline. The fallback block
    // uses the same radius (16→4, 20→5, 28→7 logical px).
    readonly property int cornerRadius: Math.max(2, Math.round(size * 0.25))
    // Decode at device pixels (at least 2x for downsampling headroom) so a
    // sharper source icon stays crisp on 150%/200% displays.
    readonly property real dpr: Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1
    readonly property int decodeSize: Math.ceil(size * Math.max(2, dpr))
    width: size
    height: size

    Rectangle {
        anchors.fill: parent
        radius: badge.cornerRadius
        antialiasing: true
        color: Expressive.surfaceContainerHigh
        visible: favImage.status !== Image.Ready

        Text {
            anchors.centerIn: parent
            text: badge.label.length > 0 ? badge.label.toUpperCase() : "·"
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: Math.max(9, Math.round(badge.size * 0.5))
            font.weight: Font.DemiBold
        }
    }

    Image {
        id: favImage
        anchors.fill: parent
        source: badge.source || ""
        sourceSize.width: badge.decodeSize
        sourceSize.height: badge.decodeSize
        fillMode: Image.PreserveAspectFit
        smooth: true
        mipmap: true
        asynchronous: true
        visible: status === Image.Ready
    }
}
