import QtQuick

// Press-and-drag surface for a completed download row. Mouse moves past the
// system drag threshold start a native OLE drag-out (copy only) through
// ShellController::beginDownloadDrag; everything else falls through to the
// row's buttons, which are declared above this item.
MouseArea {
    id: root
    property string downloadKey: ""
    property string downloadState: ""
    property bool armed: false
    property bool dragging: false
    property real pressX: 0
    property real pressY: 0
    readonly property bool canDrag: downloadState === "done"
    readonly property real dragThreshold: {
        if (Qt.styleHints && Qt.styleHints.startDragDistance > 0)
            return Qt.styleHints.startDragDistance
        return 6
    }
    acceptedButtons: Qt.LeftButton
    hoverEnabled: true
    preventStealing: canDrag
    cursorShape: canDrag ? (dragging ? Qt.ClosedHandCursor : Qt.OpenHandCursor)
                         : Qt.ArrowCursor

    onPressed: function(mouse) {
        pressX = mouse.x
        pressY = mouse.y
        armed = canDrag
        dragging = false
    }
    onPositionChanged: function(mouse) {
        if (!armed || dragging || !canDrag)
            return
        if (Math.abs(mouse.x - pressX) < dragThreshold
                && Math.abs(mouse.y - pressY) < dragThreshold)
            return
        armed = false
        dragging = true
        if (browser)
            browser.beginDownloadDrag(downloadKey)
        // DoDragDrop consumed the release; stay disarmed until a fresh press
        // so stray moves cannot start a second drag.
        dragging = false
    }
    onReleased: {
        armed = false
        dragging = false
    }
    onCanceled: {
        armed = false
        dragging = false
    }
}
