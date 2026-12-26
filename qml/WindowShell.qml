import QtQuick
import QtQuick.Window
import Breezer

// Unified frameless window shell shared by Breezer windows.
//
// Owns everything a Tender-family window should never re-implement:
//   * transparent rounded surface + square-corner state (maximized/snapped)
//   * 8 resize grips (4 edges + 4 corners) calling startSystemResize
//   * smooth 120ms maximize/restore/snap geometry animation
//   * platform-level open/close/minimize/restore fade (Window.opacity, so it
//     also covers native child HWNDs such as WebView2). Hosts must route
//     native minimize entry points (WM_SYSCOMMAND SC_MINIMIZE from Win+Down
//     or the taskbar) to minimizeWindow() so every path shares this fade.
//     Window chrome closes via requestClose(); hosts that own a close flow
//     (e.g. close confirmation, graceful download pause) expose
//     handleCloseRequested() and emit windowCloseRequested() when ready to
//     fade — the shell turns that signal into playCloseAnimation() itself,
//     so derived windows never wire the close fade. Hosts without those
//     hooks fall back to plain shell.close().
//   * edge-snap drag contract used by WindowSnapDrag (preview + half/quarter
//     targets + top-edge maximize)
//   * snap-assist candidate panel: after a left/right edge snap the base asks
//     the host for it (`host.showSnapAssist(shell, side)`), so every window
//     built on this shell gets Tender's "贴靠到另一侧" candidate panel
//   * normal/snapped/maximized geometry bookkeeping
//
// A window "inherits" this shell by making WindowShell its QML root and
// setting `host` to an object exposing screenAvailableGeometry(x, y) (the
// Breezer ShellController does). Windows that host a native child HWND
// (WebView2) must leave a small `frameInset` around that child so the edge
// grips receive mouse input; see BrowserWindow.qml.
//
// The shell starts hidden: the host sets geometry/title/tab state and then
// calls show(), so the window never flashes at (0,0) while QML constructs.
Window {
    id: shell
    objectName: "windowShell"
    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    width: 1280
    height: 820
    minimumWidth: 760
    minimumHeight: 480
    visible: false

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
    property bool openAnimating: false
    property bool closeAnimating: false
    property bool minimizeAnimating: false
    property bool wasMinimized: false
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

    function animationsAllowed() {
        return !shell.reducedMotion && !(shell.host && shell.host.windowAnimationsEnabled === false)
    }

    function playOpenAnimation() {
        openOpacityAnim.stop()
        closeOpacityAnim.stop()
        minimizeOpacityAnim.stop()
        if (!animationsAllowed() || shell.visibility === Window.Minimized) {
            shell.opacity = 1
            return
        }
        shell.openAnimating = true
        shell.opacity = 0
        openOpacityAnim.from = 0
        openOpacityAnim.to = 1
        openOpacityAnim.restart()
    }

    function playCloseAnimation() {
        if (shell.closeAnimating)
            return
        if (!animationsAllowed()) {
            completeCloseNow()
            return
        }
        openOpacityAnim.stop()
        minimizeOpacityAnim.stop()
        shell.closeAnimating = true
        closeOpacityAnim.from = shell.opacity
        closeOpacityAnim.to = 0
        closeOpacityAnim.restart()
    }

    // Unified close entry for window chrome (title-bar close button) and any
    // QML-driven close. Delegates to the host's close flow when available so
    // confirmations/graceful shutdown still run before the fade; otherwise
    // fades the window out and closes it.
    function requestClose() {
        if (shell.closeAnimating || shell.minimizeAnimating)
            return
        if (shell.host && shell.host.handleCloseRequested) {
            shell.host.handleCloseRequested()
            return
        }
        shell.playCloseAnimation()
    }

    function completeCloseNow() {
        shell.closeAnimating = false
        if (shell.host && shell.host.completeClose)
            shell.host.completeClose()
        else
            shell.close()
    }

    // Hosts emit windowCloseRequested() once the close flow is ready to fade
    // (requestClose() with no confirmations, or after user confirmation).
    Connections {
        target: shell.host
        enabled: shell.host !== null && shell.host !== undefined
        function onWindowCloseRequested() {
            shell.playCloseAnimation()
        }
    }

    function minimizeWindow() {
        if (shell.minimizeAnimating || shell.closeAnimating)
            return
        if (!animationsAllowed() || shell.visibility === Window.Minimized) {
            shell.opacity = 1
            shell.showMinimized()
            return
        }
        shell.hideSnapPreview()
        shell.minimizeAnimating = true
        minimizeOpacityAnim.from = shell.opacity
        minimizeOpacityAnim.to = 0
        minimizeOpacityAnim.restart()
    }

    function syncGeometryState() {
        if (shell.visibility === Window.Minimized
                || shell.visibility === Window.Maximized
                || shell.visibility === Window.FullScreen)
            return
        if (shell.maximized || shell.maxAnimating
                || shell.geometrySyncSuppressed || shell.fullscreen)
            return
        var cur = Qt.rect(shell.x, shell.y, shell.width, shell.height)
        // Native Win+Arrow snapping moves/resizes the window without touching
        // our QML properties; detect a half-screen geometry and mirror the
        // snapped state so corners/square + restore bookkeeping stay aligned.
        var avail = shell.availableGeometry(cur.x + cur.width / 2, cur.y + cur.height / 2)
        var side = shell.horizontalSnapSide(avail, cur)
        if (side.length > 0) {
            if (!shell.snapped)
                shell.snapped = true
            return
        }
        if (shell.snapped)
            shell.snapped = false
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

    // Tender-family base behaviour: a left/right snap offers the other open
    // windows on the opposite half. Host implements showSnapAssist(source,
    // direction); derived windows inherit this by using WindowShell.
    function requestSnapAssist(direction) {
        if (direction !== "left" && direction !== "right")
            return
        if (shell.host && shell.host.showSnapAssist)
            shell.host.showSnapAssist(shell, direction)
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
            shell.requestSnapAssist(snapSide)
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
                shell.minimizeWindow()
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

    // Unified open/close/minimize/restore fade. Window.opacity maps to the
    // platform window (layered alpha on Windows) so it also fades the native
    // WebView2 child HWND, unlike a QML item opacity.
    NumberAnimation {
        id: openOpacityAnim
        target: shell
        property: "opacity"
        duration: shell.reducedMotion ? 1 : 180
        easing.type: Easing.OutCubic
        onFinished: shell.openAnimating = false
    }
    NumberAnimation {
        id: closeOpacityAnim
        target: shell
        property: "opacity"
        duration: shell.reducedMotion ? 1 : 160
        easing.type: Easing.InCubic
        onFinished: shell.completeCloseNow()
    }
    NumberAnimation {
        id: minimizeOpacityAnim
        target: shell
        property: "opacity"
        duration: shell.reducedMotion ? 1 : 160
        easing.type: Easing.InCubic
        onFinished: {
            shell.minimizeAnimating = false
            // Keep the window fully transparent while minimized: resetting
            // opacity to 1 here would paint one opaque frame before
            // showMinimized() and look like a flash. The restore path fades
            // from this 0 via playOpenAnimation().
            shell.showMinimized()
        }
    }
    // Safety net: never leave a window stuck transparent if the host never
    // calls playOpenAnimation() (probe/standalone shells).
    Timer {
        id: openSafetyTimer
        interval: 1200
        repeat: false
        onTriggered: {
            if (!shell.openAnimating && !shell.closeAnimating && !shell.minimizeAnimating
                    && shell.opacity < 0.99 && shell.visible)
                shell.opacity = 1
        }
    }
    Component.onCompleted: {
        if (animationsAllowed())
            shell.opacity = 0
        openSafetyTimer.start()
    }

    onXChanged: shell.scheduleGeometrySync()
    onYChanged: shell.scheduleGeometrySync()
    onWidthChanged: shell.scheduleGeometrySync()
    onHeightChanged: shell.scheduleGeometrySync()
    onWindowStateChanged: shell.scheduleGeometrySync()
    onVisibilityChanged: {
        if (shell.visibility === Window.Minimized) {
            shell.wasMinimized = true
            shell.hideSnapPreview()
            if (shell.opacity > 0.001) {
                openOpacityAnim.stop()
                closeOpacityAnim.stop()
                minimizeOpacityAnim.stop()
                shell.openAnimating = false
                shell.minimizeAnimating = false
                shell.opacity = 0
            }
        } else if (shell.wasMinimized
                   && (shell.visibility === Window.Windowed
                       || shell.visibility === Window.Maximized
                       || shell.visibility === Window.FullScreen)) {
            shell.wasMinimized = false
            shell.playOpenAnimation()
        }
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
        onVisibleChanged: if (visible) snapPop.start()
        PopFade {
            id: snapPop
            target: snapCard
            reduced: shell.reducedMotion
            duration: 120
            fromScale: 0.98
        }

        Rectangle {
            id: snapCard
            anchors.fill: parent
            radius: Expressive.shapeLgInc
            color: Expressive.withAlpha(Expressive.primary, 0.18)
            border.width: 2
            border.color: Expressive.primary
        }
    }
}
