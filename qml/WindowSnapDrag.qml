import QtQuick
import QtQuick.Window
import Breezer

// Frameless title-bar drag with Tender-owned edge snapping. Replaces
// QWindow::startSystemMove() so the browser gets the same snap preview and
// half/quarter/top targets as Tender's FileWindow / FeelWindow.
//
// targetWindow must be a WindowShell (or expose the same contract):
//   maximized, snapped, normalGeometry, maxAnimating, geometrySyncSuppressed,
//   availableGeometry(px, py), showSnapPreview(x, y, w, h), hideSnapPreview(),
//   applySnapGeometry(rect), toggleMaximize(), cancelMaxAnimation(),
//   scheduleGeometrySync().
MouseArea {
    id: root
    property var targetWindow: null
    property bool supportsSnap: true
    property int edgeThreshold: 10

    property bool draggingFlag: false
    property bool restorePending: false
    property real pressGlobalX: 0
    property real pressGlobalY: 0
    property real dragOffX: 0
    property real dragOffY: 0
    property rect snapTarget: Qt.rect(0, 0, 0, 0)
    property string snapKind: ""
    property rect restoredNormal: Qt.rect(0, 0, 0, 0)
    signal dragPressed()

    acceptedButtons: Qt.LeftButton
    preventStealing: true
    hoverEnabled: false

    function clearPreview() {
        root.snapKind = ""
        if (root.targetWindow && root.targetWindow.hideSnapPreview)
            root.targetWindow.hideSnapPreview()
    }

    function setSyncSuppressed(v) {
        if (root.targetWindow && root.targetWindow.geometrySyncSuppressed !== undefined)
            root.targetWindow.geometrySyncSuppressed = v
    }

    function scheduleSync() {
        if (root.targetWindow && root.targetWindow.scheduleGeometrySync)
            root.targetWindow.scheduleGeometrySync()
    }

    function updateSnap(pt) {
        if (!root.supportsSnap || !root.targetWindow) {
            clearPreview()
            return
        }
        var avail = root.targetWindow.availableGeometry(Math.round(pt.x), Math.round(pt.y))
        if (!avail || avail.width < 120 || avail.height < 120) {
            clearPreview()
            return
        }
        var T = root.edgeThreshold
        var left = pt.x <= avail.x + T
        var right = pt.x >= avail.x + avail.width - T
        var top = pt.y <= avail.y + T
        var bottom = pt.y >= avail.y + avail.height - T
        var halfW = Math.max(targetWindow ? (targetWindow.minimumWidth || 160) : 160,
                             Math.floor(avail.width / 2))
        var halfH = Math.max(targetWindow ? (targetWindow.minimumHeight || 120) : 120,
                             Math.floor(avail.height / 2))
        var kind = ""
        var r = Qt.rect(0, 0, 0, 0)
        if (top && left) {
            kind = "tl"
            r = Qt.rect(avail.x, avail.y, halfW, halfH)
        } else if (top && right) {
            kind = "tr"
            r = Qt.rect(avail.x + avail.width - halfW, avail.y, halfW, halfH)
        } else if (top) {
            kind = "max"
            r = Qt.rect(avail.x, avail.y, avail.width, avail.height)
        } else if (left) {
            kind = "left"
            r = Qt.rect(avail.x, avail.y, halfW, avail.height)
        } else if (right) {
            kind = "right"
            r = Qt.rect(avail.x + avail.width - halfW, avail.y, halfW, avail.height)
        }
        if (kind === "" && bottom) {
            kind = "bottom"
            r = Qt.rect(avail.x, avail.y + avail.height - halfH, avail.width, halfH)
        }
        if (kind === "") {
            if (root.snapKind.length > 0)
                clearPreview()
            return
        }
        if (root.snapKind === kind && root.snapTarget.x === r.x && root.snapTarget.y === r.y
                && root.snapTarget.width === r.width && root.snapTarget.height === r.height)
            return
        root.snapKind = kind
        root.snapTarget = r
        root.targetWindow.showSnapPreview(r.x, r.y, r.width, r.height)
    }

    onPressed: (mouse) => {
        if (!targetWindow || mouse.button !== Qt.LeftButton)
            return
        var p = mapToGlobal(mouse.x, mouse.y)
        pressGlobalX = p.x
        pressGlobalY = p.y
        draggingFlag = false
        snapKind = ""
        restoredNormal = Qt.rect(0, 0, 0, 0)
        restorePending = root.supportsSnap
            && (!!(targetWindow.maximized || targetWindow.snapped)
                || targetWindow.visibility === Window.Maximized
                || targetWindow.visibility === Window.FullScreen)
        if (targetWindow.normalGeometry !== undefined) {
            if (!restorePending)
                restoredNormal = Qt.rect(targetWindow.x, targetWindow.y,
                                        targetWindow.width, targetWindow.height)
            else
                restoredNormal = targetWindow.normalGeometry
        }
        dragOffX = p.x - targetWindow.x
        dragOffY = p.y - targetWindow.y
        dragPressed()
    }

    onPositionChanged: (mouse) => {
        if (!pressed || !targetWindow)
            return
        var p = mapToGlobal(mouse.x, mouse.y)
        if (!draggingFlag) {
            if (Math.abs(p.x - pressGlobalX) < 4 && Math.abs(p.y - pressGlobalY) < 4)
                return
            draggingFlag = true
            setSyncSuppressed(true)
            if (targetWindow.cancelMaxAnimation)
                targetWindow.cancelMaxAnimation()
            if (restorePending) {
                var normal = targetWindow.normalGeometry
                if (!normal || normal.width < 160 || normal.height < 120)
                    normal = Qt.rect(targetWindow.x, targetWindow.y,
                                     targetWindow.width, targetWindow.height)
                restoredNormal = normal
                var ratio = Math.max(0.05, Math.min(0.95,
                    (pressGlobalX - targetWindow.x) / Math.max(1, targetWindow.width)))
                if (targetWindow.visibility === Window.Maximized
                        || targetWindow.visibility === Window.FullScreen)
                    targetWindow.showNormal()
                targetWindow.maximized = false
                targetWindow.snapped = false
                targetWindow.width = normal.width
                targetWindow.height = normal.height
                dragOffX = ratio * normal.width
                dragOffY = Math.min(normal.height / 2, Math.max(12, dragOffY))
                restorePending = false
            }
        }
        var nx = Math.round(p.x - dragOffX)
        var ny = Math.round(p.y - dragOffY)
        if (targetWindow.x !== nx)
            targetWindow.x = nx
        if (targetWindow.y !== ny)
            targetWindow.y = ny
        updateSnap(p)
    }

    onReleased: (mouse) => {
        var wasDragging = draggingFlag
        draggingFlag = false
        restorePending = false
        var kind = snapKind
        var target = snapTarget
        clearPreview()
        if (!wasDragging || !targetWindow || kind.length === 0) {
            setSyncSuppressed(false)
            scheduleSync()
            return
        }
        if (kind === "max") {
            if (!targetWindow.maximized && targetWindow.toggleMaximize)
                targetWindow.toggleMaximize()
        } else if (targetWindow.applySnapGeometry) {
            targetWindow.applySnapGeometry(target)
            if ((kind === "left" || kind === "right")
                    && targetWindow.requestSnapAssist)
                targetWindow.requestSnapAssist(kind)
        }
        // Dragging a snapped/maximized window out and straight into another
        // snap target must keep its original restore rect (not the pointer
        // position while dragging).
        if (restoredNormal.width >= 160 && restoredNormal.height >= 120
                && targetWindow.normalGeometry !== undefined)
            targetWindow.normalGeometry = restoredNormal
        restoredNormal = Qt.rect(0, 0, 0, 0)
        setSyncSuppressed(false)
        scheduleSync()
    }

    onCanceled: {
        draggingFlag = false
        restorePending = false
        clearPreview()
        setSyncSuppressed(false)
        scheduleSync()
    }

    onDoubleClicked: {
        if (targetWindow && targetWindow.toggleMaximize)
            targetWindow.toggleMaximize()
    }

    Connections {
        target: root.targetWindow
        function onVisibleChanged() {
            if (!root.targetWindow || !root.targetWindow.visible) {
                root.draggingFlag = false
                root.restorePending = false
                root.clearPreview()
                root.setSyncSuppressed(false)
            }
        }
    }
}
