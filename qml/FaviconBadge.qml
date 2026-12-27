import QtQuick
import QtQuick.Window
import Breezer

// Site favicon with a letter-block fallback (tabs, history, bookmarks, top sites).
Item {
    id: badge
    property string source: ""
    property string label: ""
    property int size: 16
    // Quarter-of-the-edge corners keep the same icon silhouette at every size
    // (16→4, 20→5, 28→7), matching the rounded fallback block.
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

    // Decoded at device resolution; painted through a rounded Canvas clip
    // because Image itself cannot clip to a rounded shape.
    Image {
        id: favImage
        width: badge.decodeSize
        height: badge.decodeSize
        visible: false
        source: badge.source || ""
        sourceSize.width: badge.decodeSize
        sourceSize.height: badge.decodeSize
        fillMode: Image.PreserveAspectFit
        smooth: true
        mipmap: true
        asynchronous: true
        onStatusChanged: if (status === Image.Ready) favCanvas.requestPaint()
    }

    Canvas {
        id: favCanvas
        anchors.fill: parent
        visible: favImage.status === Image.Ready
        antialiasing: true
        readonly property int cornerRadius: badge.cornerRadius
        onCornerRadiusChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            var ctx = getContext("2d");
            ctx.clearRect(0, 0, width, height);
            if (favImage.status !== Image.Ready)
                return;
            var w = width, h = height;
            var r = Math.min(cornerRadius, Math.min(w, h) / 2);
            ctx.save();
            ctx.beginPath();
            ctx.moveTo(r, 0);
            ctx.lineTo(w - r, 0);
            ctx.arcTo(w, 0, w, r, r);
            ctx.lineTo(w, h - r);
            ctx.arcTo(w, h, w - r, h, r);
            ctx.lineTo(r, h);
            ctx.arcTo(0, h, 0, h - r, r);
            ctx.lineTo(0, r);
            ctx.arcTo(0, 0, r, 0, r);
            ctx.closePath();
            ctx.clip();
            var pw = favImage.paintedWidth > 0 ? favImage.paintedWidth : badge.decodeSize;
            var ph = favImage.paintedHeight > 0 ? favImage.paintedHeight : badge.decodeSize;
            var scale = Math.min(w / pw, h / ph);
            var dw = pw * scale;
            var dh = ph * scale;
            ctx.drawImage(favImage, (w - dw) / 2, (h - dh) / 2, dw, dh);
            ctx.restore();
        }
    }
}
