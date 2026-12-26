import QtQuick
import QtQuick.Window
import Breezer

// Unified frameless window shell shared by Breezer windows.
//
// Owns everything a Tender-family window should never re-implement:
//   * transparent rounded surface + square-corner state (maximized/snapped)
//   * 8 resize grips (4 edges + 4 corners) calling startSystemResize
//   * smooth 120ms maximize/restore/snap geometry animation
//   * edge-snap drag contract used by WindowSnapDrag (preview + half/quarter
//     targets + top-edge maximize)
//   * normal/snapped/maximized geometry bookkeeping
//
// A window "inherits" this shell by making WindowShell its QML root and
// setting `host` to an object exposing screenAvailableGeometry(x, y) (the
// Breezer ShellController does). Windows that host a native child HWND
// (WebView2) must leave a small `frameInset` around that child so the edge
// grips receive mouse input; see BrowserWindow.qml.
Window {
    id: shell
    objectName: "windowShell"
    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    width: 1280
    height: 820
    minimumWidth: 760
    minimumHeight: 480
    visible: true

    // Optional host object (QC++ backend) providing screenAvailableGeometry.
    property var host: null

    // Shell state shared with WindowSnapDrag and C++ (window region/border).
    property bool maximized: false
    property bool snapped: false
    property bool maxAnimating: false
    property rect normalGeometry: Qt.rect(0, 0, 1280, 820)
    property bool fullscreen: false
    property bool geometrySyncSuppressed: false
    property bool reducedMotion: false
    property bool resizable: true
    property bool showWindowEdge: false
    property int cornerRadius: Expressive.shapeXl
    property color surfaceColor: Expressive.surfaceContainer

    readonly property bool isMaximized: maximized || visibility === Window.Maximized
    readonly property bool isFullscreen: fullscreen || visibility === Window.FullScreen
    readonly property bool squareCorners: isMaximized || snapped || isFullscreen
    readonly property int shellRadius: squareCorners ? 0 : cornerRadius

    // ---- geometry helpers -------------------------------------------------

    function availableGeometry(px, py) {
        if (shell.host && shell.host.screenAvailableGeometry) {
            var r = shell.host.screenAvailableGeometry(Math.round(px), Math.round(py))
            if (r && r.width > 120 && r.height > 120)
                return Qt.rect(r.x, r.y, r.width, r.height)
        }
        var s = shell.screen
        if (s) {
            var w = s.desktopAvailableWidth || s.width
            var h = s.desktopAvailableHeight || s.height
            if (w > 120 && h > 120)
                return Qt.rect(0, 0, w, h)
        }
        return Qt.rect(0, 0, 1920, 1080)
    }

    function syncGeometryState() {
        if (shell.visibility === Window.Minimized
                || shell.visibility === Window.Maximized
                || shell.visibility === Window.FullScreen)
            return
        if (shell.maximized || shell.snapped || shell.maxAnimating
                || shell.geometrySyncSuppressed || shell.fullscreen)
            return
        var cur = Qt.rect(shell.x, shell.y, shell.width, shell.height)
        if (cur.width >= shell.minimumWidth && cur.height >= shell.minimumHeight)
            shell.normalGeometry = cur
    }

    function scheduleGeometrySync() {
        geometrySyncTimer.restart()
    }

    function cancelMaxAnimation() {
        geomAnim.stop()
        shell.maxAnimating = false
    }

    function animateGeometryTo(target, settleKind) {
        var tx = Math.round(target.x)
        var ty = Math.round(target.y)
        var tw = Math.max(shell.minimumWidth, Math.round(target.width))
        var th = Math.max(shell.minimumHeight, Math.round(target.height))
        geomAnim.stop()
        if (shell.reducedMotion || shell.visibility === Window.Minimized) {
            shell.x = tx
            shell.y = ty
            shell.width = tw
            shell.height = th
            shell.maxAnimating = false
            return
        }
        shell.maxAnimating = true
        animX.to = tx
        animY.to = ty
        animW.to = tw
        animH.to = th
        geomAnim.start()
    }

    function toggleMaximize() {
        if (shell.isFullscreen)
            return
        var oldRect = Qt.rect(shell.x, shell.y, shell.width, shell.height)
        if (shell.visibility === Window.Maximized) {
            // OS-native maximize (Win+Up/snap): restore, then take over state.
            shell.showNormal()
            shell.maximized = false
            shell.snapped = false
            shell.scheduleGeometrySync()
            return
        }
        if (!shell.maximized) {
            var avail = shell.availableGeometry(oldRect.x + oldRect.width / 2,
                                                oldRect.y + oldRect.height / 2)
            if (!shell.snapped)
                shell.normalGeometry = oldRect
            shell.maximized = true
            shell.snapped = false
            shell.animateGeometryTo(avail, "maximize")
        } else {
            var target = shell.normalGeometry
            shell.maximized = false
            shell.snapped = false
            shell.animateGeometryTo(target, "restore")
        }
    }

    function applySnapGeometry(target) {
        if (!target || target.width < 120 || target.height < 120)
            return
        if (!shell.snapped && !shell.maximized && !shell.maxAnimating
                && shell.visibility === Window.Windowed)
            shell.normalGeometry = Qt.rect(shell.x, shell.y, shell.width, shell.height)
        if (shell.visibility === Window.Maximized || shell.visibility === Window.FullScreen)
            shell.showNormal()
        shell.maximized = false
        shell.snapped = true
        shell.animateGeometryTo(target, "restore")
    }

    function horizontalSnapSide(avail, cur) {
        var tol = 6
        var w = Math.max(shell.minimumWidth, Math.floor(avail.width / 2))
        var left = Qt.rect(avail.x, avail.y, w, avail.height)
        var right = Qt.rect(avail.x + avail.width - w, avail.y, w, avail.height)
        if (Math.abs(cur.x - left.x) <= tol && Math.abs(cur.y - left.y) <= tol
                && Math.abs(cur.width - left.width) <= tol
                && Math.abs(cur.height - left.height) <= tol)
            return "left"
        if (Math.abs(cur.x - right.x) <= tol && Math.abs(cur.y - right.y) <= tol
                && Math.abs(cur.width - right.width) <= tol
                && Math.abs(cur.height - right.height) <= tol)
            return "right"
        return ""
    }

    // Left/Right/Up/Down snap used by future hotkey hooks.
    function snapWindow(direction) {
        if (direction === "left" || direction === "right") {
            var cur = Qt.rect(shell.x, shell.y, shell.width, shell.height)
            var avail = shell.availableGeometry(cur.x + cur.width / 2, cur.y + cur.height / 2)
            var side = shell.snapped ? shell.horizontalSnapSide(avail, cur) : ""
            if (side.length > 0 && side !== direction) {
                var target = shell.normalGeometry
                shell.maximized = false
                shell.snapped = false
                shell.animateGeometryTo(target, "restore")
                return ""
            }
            var w = Math.max(shell.minimumWidth, Math.floor(avail.width / 2))
            var snapSide = side === direction
                ? (direction === "left" ? "right" : "left") : direction
            shell.applySnapGeometry(Qt.rect(snapSide === "left" ? avail.x
                                                               : avail.x + avail.width - w,
                                            avail.y, w, avail.height))
            return snapSide
        } else if (direction === "up") {
            if (!shell.maximized)
                shell.toggleMaximize()
        } else if (direction === "down") {
            if (shell.maximized || shell.snapped) {
                var restore = shell.normalGeometry
                shell.maximized = false
                shell.snapped = false
                shell.animateGeometryTo(restore, "restore")
            } else {
                shell.showMinimized()
            }
        }
        return ""
    }

    // ---- snap preview overlay --------------------------------------------

    function showSnapPreview(x, y, w, h) {
        snapPreview.x = Math.round(x)
        snapPreview.y = Math.round(y)
        snapPreview.width = Math.max(1, Math.round(w))
        snapPreview.height = Math.max(1, Math.round(h))
        if (!snapPreview.visible)
            snapPreview.visible = true
    }

    function hideSnapPreview() {
        if (snapPreview.visible)
            snapPreview.visible = false
    }

    // ---- surface + geometry animation ------------------------------------

    Rectangle {
        id: surface
        anchors.fill: parent
        z: -1
        radius: shell.shellRadius
        color: shell.surfaceColor
        Behavior on radius {
            enabled: !shell.reducedMotion
            NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
        }
    }

    ParallelAnimation {
        id: geomAnim
        NumberAnimation {
            id: animX
            target: shell
            property: "x"
            duration: shell.reducedMotion ? 1 : 120
            easing.type: Easing.BezierSpline
            easing.bezierCurve: [0.2, 0.0, 0.0, 1.0]
        }
        NumberAnimation {
            id: animY
            target: shell
            property: "y"
            duration: shell.reducedMotion ? 1 : 120
            easing.type: Easing.BezierSpline
            easing.bezierCurve: [0.2, 0.0, 0.0, 1.0]
        }
        NumberAnimation {
            id: animW
            target: shell
            property: "width"
            duration: shell.reducedMotion ? 1 : 120
            easing.type: Easing.BezierSpline
            easing.bezierCurve: [0.2, 0.0, 0.0, 1.0]
        }
        NumberAnimation {
            id: animH
            target: shell
            property: "height"
            duration: shell.reducedMotion ? 1 : 120
            easing.type: Easing.BezierSpline
            easing.bezierCurve: [0.2, 0.0, 0.0, 1.0]
        }
        onFinished: {
            shell.maxAnimating = false
            shell.scheduleGeometrySync()
        }
    }

    Timer {
        id: geometrySyncTimer
        interval: 80
        repeat: false
        onTriggered: shell.syncGeometryState()
    }

    onXChanged: shell.scheduleGeometrySync()
    onYChanged: shell.scheduleGeometrySync()
    onWidthChanged: shell.scheduleGeometrySync()
    onHeightChanged: shell.scheduleGeometrySync()
    onWindowStateChanged: shell.scheduleGeometrySync()
    onVisibilityChanged: {
        if (shell.visibility === Window.Minimized)
            shell.hideSnapPreview()
    }
    onMaximizedChanged: if (shell.host && shell.host.refreshWindowFrame) shell.host.refreshWindowFrame()
    onSnappedChanged: if (shell.host && shell.host.refreshWindowFrame) shell.host.refreshWindowFrame()
    onFullscreenChanged: if (shell.host && shell.host.refreshWindowFrame) shell.host.refreshWindowFrame()

    // Optional 1px edge line (Tender FileWindow style) for Windows without a
    // native frame. Off by default for the browser chrome.
    Rectangle {
        id: windowEdge
        anchors.fill: parent
        z: 860
        enabled: false
        visible: shell.showWindowEdge && !shell.squareCorners
        radius: shell.shellRadius
        color: "transparent"
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.content, 0.22)
    }

    // ---- 8 resize grips (4 edges + 4 corners) ----------------------------

    component ResizeGrip: MouseArea {
        id: grip
        property int edges: Qt.LeftEdge
        property int gripCursor: Qt.SizeHorCursor
        acceptedButtons: Qt.LeftButton
        hoverEnabled: true
        enabled: shell.resizable && !shell.maximized && !shell.maxAnimating
                 && !shell.fullscreen && !shell.isFullscreen
        cursorShape: enabled ? gripCursor : Qt.ArrowCursor
        onPressed: (mouse) => {
            if (mouse.button !== Qt.LeftButton)
                return
            if (shell.snapped || shell.visibility === Window.Maximized) {
                shell.snapped = false
                shell.maximized = false
            }
            shell.startSystemResize(grip.edges)
        }
    }

    ResizeGrip {
        z: 850
        x: 0
        anchors.top: parent.top
        anchors.topMargin: 8
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 8
        width: 6
        edges: Qt.LeftEdge
        gripCursor: Qt.SizeHorCursor
    }
    ResizeGrip {
        z: 850
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.topMargin: 8
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 8
        width: 6
        edges: Qt.RightEdge
        gripCursor: Qt.SizeHorCursor
    }
    ResizeGrip {
        z: 850
        y: 0
        anchors.left: parent.left
        anchors.leftMargin: 8
        anchors.right: parent.right
        anchors.rightMargin: 8
        height: 5
        edges: Qt.TopEdge
        gripCursor: Qt.SizeVerCursor
    }
    ResizeGrip {
        z: 850
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.leftMargin: 8
        anchors.right: parent.right
        anchors.rightMargin: 8
        height: 6
        edges: Qt.BottomEdge
        gripCursor: Qt.SizeVerCursor
    }
    // Top corners stay inside the 8px tab-strip margins so tab clicks are not
    // stolen; the 28px rounded arc leaves enough of the 8x24 strip reachable.
    ResizeGrip {
        z: 852
        x: 0
        y: 0
        width: 8
        height: 24
        edges: Qt.LeftEdge | Qt.TopEdge
        gripCursor: Qt.SizeFDiagCursor
    }
    ResizeGrip {
        z: 852
        anchors.right: parent.right
        y: 0
        width: 8
        height: 24
        edges: Qt.RightEdge | Qt.TopEdge
        gripCursor: Qt.SizeBDiagCursor
    }
    // WebView2 hosts its own child HWNDs in another process, so QML items
    // behind them never see mouse input. The two bottom-corner grips therefore
    // live in tiny transparent no-focus tool windows owned by this shell that
    // track the window rect and forward the press to startSystemResize().
    property bool cornerOverlaysEnabled: visible && active
        && visibility === Window.Windowed && !squareCorners && !maxAnimating
        && !geometrySyncSuppressed && resizable

    Window {
        id: gripBottomLeft
        objectName: "cornerGripBottomLeft"
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
               | Qt.WindowDoesNotAcceptFocus | Qt.NoDropShadowWindowHint
        transientParent: shell
        color: "transparent"
        width: 28
        height: 28
        visible: shell.cornerOverlaysEnabled
        x: shell.x
        y: shell.y + shell.height - height

        Rectangle {
            anchors.fill: parent
            color: Qt.rgba(0, 0, 0, 0.004)
            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.SizeBDiagCursor
                onPressed: (mouse) => {
                    if (mouse.button === Qt.LeftButton)
                        shell.startSystemResize(Qt.LeftEdge | Qt.BottomEdge)
                }
            }
        }
    }

    Window {
        id: gripBottomRight
        objectName: "cornerGripBottomRight"
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
               | Qt.WindowDoesNotAcceptFocus | Qt.NoDropShadowWindowHint
        transientParent: shell
        color: "transparent"
        width: 28
        height: 28
        visible: shell.cornerOverlaysEnabled
        x: shell.x + shell.width - width
        y: shell.y + shell.height - height

        Rectangle {
            anchors.fill: parent
            color: Qt.rgba(0, 0, 0, 0.004)
            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.SizeFDiagCursor
                onPressed: (mouse) => {
                    if (mouse.button === Qt.LeftButton)
                        shell.startSystemResize(Qt.RightEdge | Qt.BottomEdge)
                }
            }
        }
    }

    // Topmost snap preview, owned by the shell so every window gets Tender's
    // edge-snap feedback without a global overlay window in C++.
    Window {
        id: snapPreview
        objectName: "snapPreviewWindow"
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowTransparentForInput
               | Qt.WindowDoesNotAcceptFocus | Qt.WindowStaysOnTopHint
               | Qt.NoDropShadowWindowHint
        color: "transparent"
        visible: false
        transientParent: shell

        Rectangle {
            anchors.fill: parent
            radius: Expressive.shapeLgInc
            color: Expressive.withAlpha(Expressive.primary, 0.18)
            border.width: 2
            border.color: Expressive.primary
        }
    }
}
