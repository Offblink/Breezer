import QtQuick
import QtQuick.Window
import Breezer

WindowShell {
    id: win
    objectName: "browserWindow"
    host: browser
    reducedMotion: browser ? browser.reducedMotion : false
    fullscreen: browser ? browser.fullScreen : false
    width: 1280
    height: 820
    minimumWidth: 760
    minimumHeight: 480
    title: (browser && browser.title.length > 0 ? browser.title + " — " : "") + "Breezer"

    Binding {
        target: Expressive
        property: "dark"
        value: browser ? browser.darkTheme : true
    }
    Binding {
        target: Expressive
        property: "accent"
        value: browser ? browser.accentName : "cobalt"
    }

    readonly property bool fullScreenMode: browser ? browser.fullScreen : false
    readonly property bool showChrome: !fullScreenMode
    readonly property int tabStripHeight: 40
    readonly property int toolbarHeight: 44
    readonly property int findBarHeight: 40
    // Left bookmarks rail: occupies no layout space; it slides out when the
    // pointer approaches the left edge of the window (either the QML frame
    // strip around the WebView2 child HWND, or the page's left-edge probe
    // reported through ShellController::contentEdgeHover) and collapses after
    // the pointer leaves.
    property bool bookmarksBarRevealed: false
    readonly property bool barAvailable: showChrome && browser && browser.bookmarksBarVisible
    readonly property bool barVisible: barAvailable && bookmarksBarRevealed
    readonly property int barY: showChrome ? chromeHeight : 0
    readonly property bool edgeHover: browser ? browser.contentEdgeHover : false
    onBarAvailableChanged: if (!barAvailable) bookmarksBarRevealed = false
    onActiveChanged: {
        if (!active) {
            bookmarksBarRevealed = false
            tabStrip.hideTabTip()
        }
    }
    onShowChromeChanged: if (!showChrome) tabStrip.hideTabTip()
    onEdgeHoverChanged: {
        if (edgeHover) {
            bookmarksBarRevealed = true
            hideBarTimer.stop()
        } else if (barVisible && !barTriggerHover.hovered && !barHover.hovered
                   && !folderMenu.visible) {
            hideBarTimer.restart()
        }
    }
    // Grips live in the 6px chrome-coloured frame around the WebView2 child
    // HWND (which is above QML); maximized/snapped/fullscreen windows drop it.
    readonly property int frameInset: (win.squareCorners || win.fullScreenMode) ? 0 : 6
    readonly property bool findBarVisible: showChrome && browser && browser.findVisible
    // Smooth reveal progress for the layout-in find bar (no instant jumps).
    property real findRevealProgress: 0
    onFindBarVisibleChanged: {
        findRevealAnim.to = findBarVisible ? 1 : 0
        findRevealAnim.restart()
    }
    NumberAnimation {
        id: findRevealAnim
        target: win
        property: "findRevealProgress"
        duration: reduced ? 1 : 150
        easing.type: Easing.OutCubic
    }
    readonly property int chromeHeight: showChrome
        ? tabStripHeight + toolbarHeight + Math.round(findBarHeight * findRevealProgress)
        : 0
    readonly property string internalPage: browser ? browser.internalPage : ""
    readonly property bool contentPending: browser ? browser.contentPending : false
    readonly property bool reduced: browser ? browser.reducedMotion : false

    ListModel { id: tabModel }

    function displayUrl(u, full) {
        if (!u || u === "about:blank")
            return ""
        var s = String(u)
        if (browser) {
            var lp = browser.localFilePath(s)
            if (lp && lp.length > 0)
                return "file:///" + lp
        }
        if (!full) {
            s = s.replace(/^https?:\/\//, "")
            if (s.length > 1 && s.charAt(s.length - 1) === "/")
                s = s.slice(0, -1)
        }
        return s
    }

    function focusOmnibox() {
        win.requestActivate()
        omniboxInput.forceActiveFocus()
        omniboxInput.selectAll()
    }

    function blurChromeInputs(closeMenus) {
        tabStrip.hideTabTip()
        if (omniboxPopup.open || omniboxPopup.visible)
            omniboxPopup.close(true)
        if (omniboxInput.activeFocus)
            omniboxInput.focus = false
        if (closeMenus !== false) {
            if (mainMenu.visible)
                mainMenu.close()
            if (folderMenu.visible)
                folderMenu.close()
            bookmarksBarRevealed = false
        }
        if (browser && browser.contextMenuVisible)
            browser.closeContextMenu()
    }

    function syncTabs() {
        var desired = browser ? browser.tabs : []
        var wanted = {}
        var i, j
        for (i = 0; i < desired.length; ++i)
            wanted[desired[i].id] = true
        // A delegate can vanish while it is dragged (tab closed / detached).
        if (tabStrip.dragIndex >= tabModel.count
                || (tabStrip.dragIndex >= 0 && !wanted[tabModel.get(tabStrip.dragIndex).tabId])) {
            tabStrip.shiftAnim = false
            tabStrip.dragIndex = -1
            tabStrip.targetIndex = -1
        }
        for (i = tabModel.count - 1; i >= 0; --i) {
            if (!wanted[tabModel.get(i).tabId])
                tabModel.remove(i)
        }
        for (i = 0; i < desired.length; ++i) {
            var d = desired[i]
            var found = -1
            for (j = i; j < tabModel.count; ++j) {
                if (tabModel.get(j).tabId === d.id) {
                    found = j
                    break
                }
            }
            if (found < 0) {
                tabModel.insert(i, {
                    tabId: d.id,
                    title: d.title || "",
                    url: d.url || "",
                    favicon: d.favicon || "",
                    loading: !!d.loading,
                    active: !!d.active,
                    letter: d.letter || "·",
                    internal: d.internal || "",
                    error: !!d.error,
                    suspended: !!d.suspended
                })
            } else {
                if (found !== i)
                    tabModel.move(found, i, 1)
                var cur = tabModel.get(i)
                if (cur.title !== (d.title || ""))
                    tabModel.setProperty(i, "title", d.title || "")
                if (cur.url !== (d.url || ""))
                    tabModel.setProperty(i, "url", d.url || "")
                if (cur.favicon !== (d.favicon || ""))
                    tabModel.setProperty(i, "favicon", d.favicon || "")
                if (cur.letter !== (d.letter || "·"))
                    tabModel.setProperty(i, "letter", d.letter || "·")
                if (cur.loading !== !!d.loading)
                    tabModel.setProperty(i, "loading", !!d.loading)
                if (cur.active !== !!d.active)
                    tabModel.setProperty(i, "active", !!d.active)
                if (cur.internal !== (d.internal || ""))
                    tabModel.setProperty(i, "internal", d.internal || "")
                if (cur.error !== !!d.error)
                    tabModel.setProperty(i, "error", !!d.error)
                if (cur.suspended !== !!d.suspended)
                    tabModel.setProperty(i, "suspended", !!d.suspended)
            }
        }
        while (tabModel.count > desired.length)
            tabModel.remove(tabModel.count - 1)
        var activeIdx = browser ? browser.activeTabIndex : -1
        var activeKey = (activeIdx >= 0 && activeIdx < tabModel.count)
            ? tabModel.get(activeIdx).tabId : ""
        if (activeKey !== tabStrip.lastActiveKey || tabModel.count !== tabStrip.lastCount) {
            tabStrip.lastActiveKey = activeKey
            tabStrip.lastCount = tabModel.count
            tabStrip.hideTabTip()
            Qt.callLater(tabStrip.revealActiveTab)
        }
    }

    function reportGeometry() {
        if (!contentArea || !browser)
            return
        var p = contentArea.mapToItem(null, 0, 0)
        browser.updateContentGeometry(p.x, p.y, contentArea.width, contentArea.height)
    }

    // NOTE: Qt Quick's swapchain composites over the WebView2 child HWND, so
    // QML paints only the chrome; the content rect stays transparent and the
    // engine shows through. Internal QML pages cover the whole content rect
    // after the engine is hidden.

    // ---- chrome (tab strip + toolbar + bookmarks bar) ----
    Item {
        id: chrome
        visible: win.showChrome
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: win.chromeHeight
        // Chrome stays above the content internal pages so the hover-revealed
        // bookmarks bar (which overflows this item downward) floats over the
        // WebView2/QML content without changing its layout height.
        z: 500

        Rectangle {
            anchors.fill: parent
            radius: win.fullScreenMode ? 0 : win.shellRadius
            color: Expressive.surfaceContainer
        }
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: win.fullScreenMode ? parent.height : Math.max(0, parent.height - win.shellRadius)
            color: Expressive.surfaceContainer
        }

        // ---- tab strip (44) ----
        Item {
            id: tabStrip
            objectName: "tabStrip"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: win.tabStripHeight
            property int dragIndex: -1
            property int targetIndex: -1
            property bool shiftAnim: false
            property bool dragMoved: false
            property real pointerX: 0
            property real dragOffset: 0
            property real pressX: 0
            property real dragWidth: 0

            // Adaptive tab sizing + overflow scroll, same recipe as Tender's
            // taskbar: tabs share the strip width down to 40 (icon-only below
            // 76, matching Tender's window buttons), then the strip scrolls.
            readonly property real tabPreferredWidth: 168
            readonly property real tabMinWidth: 40
            readonly property real tabSpacing: 2
            readonly property real tabShare: {
                var n = tabModel.count
                if (n <= 0 || tabArea.width <= 0)
                    return tabPreferredWidth
                var usable = tabArea.width - Math.max(0, n - 1) * tabSpacing
                return Math.max(tabMinWidth, Math.floor(usable / n))
            }
            readonly property real tabWidth: Math.min(tabPreferredWidth, tabShare)
            // When tabs overflow, 22px gutters on both sides hold the scroll
            // arrows and clip the tab viewport, so arrows never cover a tab.
            readonly property real scrollArrowSlot: 22
            readonly property bool canScroll: tabList.contentWidth - tabArea.width > 0.5
            readonly property real viewportWidth: Math.max(0, tabArea.width
                - (canScroll ? scrollArrowSlot * 2 : 0))
            property real scrollX: 0
            readonly property real maxScroll: Math.max(0, tabList.contentWidth - viewportWidth)
            onMaxScrollChanged: if (scrollX > maxScroll) scrollX = Math.max(0, maxScroll)
            property string lastActiveKey: ""
            property int lastCount: -1
            property string tipText: ""
            property real tipCenterX: 0
            property real tipTopY: 0
            property bool tipVisible: false

            function scrollBy(dx) {
                hideTabTip()
                scrollX = Math.max(0, Math.min(maxScroll, scrollX + dx))
            }
            function revealActiveTab() {
                if (dragIndex >= 0 || !win.visible)
                    return
                var idx = browser ? browser.activeTabIndex : -1
                if (idx < 0 || idx >= tabModel.count)
                    return
                var item = tabList.itemAtIndex(idx)
                if (!item) {
                    revealRetry.restart()
                    return
                }
                var left = item.x
                var right = left + item.width
                var vw = viewportWidth
                if (left < scrollX)
                    scrollX = Math.max(0, left)
                else if (right > scrollX + vw)
                    scrollX = Math.min(maxScroll, right - vw)
            }
            function showTabTip(text, item) {
                if (!text || text.length <= 0 || dragIndex >= 0) {
                    hideTabTip()
                    return
                }
                var p = item.mapToGlobal(item.width / 2, item.height)
                tipText = text
                tipCenterX = p.x
                tipTopY = p.y
                if (tipVisible) {
                    presentTabTip()
                    return
                }
                tipDelay.restart()
            }
            function presentTabTip() {
                if (!tipText || tipText.length <= 0) {
                    hideTabTip()
                    return
                }
                var maxW = Math.max(48, win.width - 16)
                var w = Math.max(48, Math.min(Math.ceil(tabTipMetrics.width) + 32, maxW))
                var h = 32
                tabTipWindow.width = w
                tabTipWindow.height = h
                tabTipWindow.x = Math.round(Math.max(win.x + 8,
                    Math.min(win.x + win.width - w - 8, tipCenterX - w / 2)))
                tabTipWindow.y = Math.round(tipTopY + 6)
                tabTipWindow.visible = true
                tipVisible = true
            }
            function hideTabTip() {
                tipDelay.stop()
                if (!tipVisible && !tabTipWindow.visible)
                    return
                tipVisible = false
                tabTipWindow.visible = false
            }

            Timer {
                id: tipDelay
                interval: 300
                onTriggered: tabStrip.presentTabTip()
            }
            Timer {
                id: revealRetry
                interval: 20
                onTriggered: tabStrip.revealActiveTab()
            }

            WheelHandler {
                acceptedDevices: PointerDevice.Mouse
                onWheel: (event) => {
                    var delta = event.angleDelta.x !== 0 ? event.angleDelta.x : event.angleDelta.y
                    if (delta === 0)
                        return
                    var ctrl = (event.modifiers & Qt.ControlModifier) !== 0
                    if (tabStrip.canScroll && !ctrl) {
                        tabStrip.scrollBy(-delta * 0.6)
                    } else {
                        var n = browser ? browser.tabs.length : 0
                        if (n > 1)
                            browser.selectTab((browser.activeTabIndex + (delta < 0 ? 1 : -1) + n) % n)
                    }
                }
            }

            // Title-bar drag with Tender-style edge snap preview / half / quarter / top-max.
            WindowSnapDrag {
                anchors.fill: parent
                targetWindow: win
                onDragPressed: win.blurChromeInputs()
            }

            Item {
                id: tabArea
                anchors.left: parent.left
                anchors.leftMargin: 8
                anchors.right: newTabBtn.left
                anchors.rightMargin: 4
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                clip: true
                onWidthChanged: Qt.callLater(tabStrip.revealActiveTab)

                // Clipped tab viewport; inset by the arrow gutters while
                // overflowing so the arrows never draw over a tab.
                Item {
                    id: tabViewport
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.leftMargin: tabStrip.canScroll ? tabStrip.scrollArrowSlot : 0
                    anchors.rightMargin: tabStrip.canScroll ? tabStrip.scrollArrowSlot : 0
                    clip: true

                    ListView {
                        id: tabList
                        x: -tabStrip.scrollX
                        anchors.top: parent.top
                        anchors.topMargin: 4
                        width: Math.max(tabViewport.width, contentWidth)
                        height: 32
                        orientation: ListView.Horizontal
                        spacing: 2
                        clip: false
                        interactive: false
                        boundsBehavior: Flickable.StopAtBounds
                        model: tabModel
                        // Same pattern as Tender's taskbar: drag previews shift
                        // siblings via Behavior on x; drop snaps with empty move
                        // transitions so nothing bounces, while close/add reflow
                        // animates through displaced.
                        move: Transition {}
                        moveDisplaced: Transition {}
                        displaced: Transition {
                            NumberAnimation {
                                property: "x"
                                duration: win.reduced ? 1 : 220
                                easing.type: Easing.OutCubic
                            }
                        }
                        add: Transition {
                            NumberAnimation {
                                property: "opacity"
                                from: 0
                                to: 1
                                duration: win.reduced ? 1 : 160
                                easing.type: Easing.OutCubic
                            }
                        }
                        remove: Transition {
                            NumberAnimation {
                                property: "opacity"
                                to: 0
                                duration: win.reduced ? 1 : 140
                                easing.type: Easing.OutCubic
                            }
                        }
                        populate: Transition {
                            NumberAnimation {
                                property: "opacity"
                                from: 0
                                to: 1
                                duration: win.reduced ? 1 : 160
                            }
                        }
    
                        delegate: Item {
                            id: tabSlot
                            property int delegateIndex: index
                            property bool didDrag: false
                            property bool isDragging: tabStrip.dragIndex === index && tabStrip.dragMoved
                            property real shift: {
                                var D = tabStrip.dragIndex
                                var H = tabStrip.targetIndex
                                if (D < 0 || H < 0 || index === D)
                                    return 0
                                var w = tabStrip.dragWidth + tabList.spacing
                                if (D < H && index > D && index <= H)
                                    return -w
                                if (D > H && index >= H && index < D)
                                    return w
                                return 0
                            }
                            readonly property bool iconOnly: width < 76
                            readonly property bool hovered: tabMouse.containsMouse || closeMouse.containsMouse
                            readonly property string displayTitle: model.title && model.title.length > 0
                                ? model.title : "新标签页"
                            width: tabStrip.tabWidth
                            height: 32
                            z: isDragging ? 20 : 0
                            opacity: isDragging ? 0.82 : 1.0
    
                            Rectangle {
                                id: tabChip
                                width: tabSlot.width
                                height: tabSlot.height
                                x: tabSlot.isDragging
                                    ? (tabStrip.pointerX - tabStrip.dragOffset - tabSlot.x)
                                    : tabSlot.shift
                                Behavior on x {
                                    enabled: !tabSlot.isDragging && tabStrip.shiftAnim
                                    NumberAnimation {
                                        duration: win.reduced ? 1 : 180
                                        easing.type: Easing.OutBack
                                        easing.overshoot: 1.04
                                    }
                                }
                                radius: Expressive.shapeMd
                                color: model.active ? Expressive.surfaceContainerHigh
                                     : (tabSlot.hovered ? Expressive.hover : "transparent")
                                clip: true
    
                                FaviconBadge {
                                    width: 16
                                    height: 16
                                    size: 16
                                    source: model.favicon || ""
                                    label: model.letter
                                    visible: !model.loading
                                        && !(tabSlot.iconOnly && tabSlot.hovered)
                                    anchors.left: parent.left
                                    anchors.leftMargin: tabSlot.iconOnly
                                        ? Math.round((tabSlot.width - 16) / 2) : 10
                                    anchors.verticalCenter: parent.verticalCenter
                                }
    
                                // Animated loading ring in place of the favicon while
                                // the tab is loading (static arc under reduced motion).
                                Item {
                                    id: tabSpinner
                                    width: 16
                                    height: 16
                                    visible: model.loading
                                        && !(tabSlot.iconOnly && tabSlot.hovered)
                                    anchors.left: parent.left
                                    anchors.leftMargin: tabSlot.iconOnly
                                        ? Math.round((tabSlot.width - 16) / 2) : 10
                                    anchors.verticalCenter: parent.verticalCenter
                                    z: 5
    
                                    Canvas {
                                        id: spinnerCanvas
                                        anchors.fill: parent
                                        onPaint: {
                                            var ctx = getContext("2d");
                                            ctx.clearRect(0, 0, width, height);
                                            ctx.strokeStyle = Expressive.primary;
                                            ctx.lineWidth = 2;
                                            ctx.lineCap = "round";
                                            ctx.beginPath();
                                            ctx.arc(width / 2, height / 2, 5.5, 0.3,
                                                    0.3 + Math.PI * 1.45, false);
                                            ctx.stroke();
                                        }
                                    }
                                    RotationAnimator {
                                        target: tabSpinner
                                        from: 0
                                        to: 360
                                        duration: 800
                                        loops: Animation.Infinite
                                        running: model.loading && !win.reduced
                                    }
                                    Connections {
                                        target: Expressive
                                        function onDarkChanged() { spinnerCanvas.requestPaint() }
                                        function onAccentChanged() { spinnerCanvas.requestPaint() }
                                    }
                                }
    
                                Text {
                                    visible: !tabSlot.iconOnly
                                    anchors.left: parent.left
                                    anchors.leftMargin: 34
                                    anchors.right: closeBtn.left
                                    anchors.rightMargin: 4
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: tabSlot.displayTitle
                                    color: model.active ? Expressive.content : Expressive.contentVariant
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: 13
                                    font.weight: model.active ? Font.Medium : Font.Normal
                                    elide: Text.ElideRight
                                }
    
                                Rectangle {
                                    visible: model.loading
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    anchors.leftMargin: tabSlot.iconOnly ? 6 : 8
                                    anchors.rightMargin: tabSlot.iconOnly ? 6 : 8
                                    height: 2
                                    radius: Expressive.shapeFull
                                    color: Expressive.primary
                                }
    
                                MouseArea {
                                    id: tabMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    acceptedButtons: Qt.LeftButton | Qt.MiddleButton
    
                                    function targetAt(localX) {
                                        var center = localX - tabStrip.dragOffset + tabSlot.width / 2
                                        var count = 0
                                        var children = tabList.contentItem.children
                                        for (var i = 0; i < children.length; ++i) {
                                            var c = children[i]
                                            if (c === tabSlot || c.delegateIndex === undefined)
                                                continue
                                            if (c.x + c.width / 2 < center)
                                                count++
                                        }
                                        return count
                                    }
    
                                    onEntered: tabStrip.showTabTip(tabSlot.displayTitle, tabSlot)
                                    onExited: tabStrip.hideTabTip()
                                    onPressed: (mouse) => {
                                        if (mouse.button !== Qt.LeftButton)
                                            return
                                        win.blurChromeInputs()
                                        var p = tabMouse.mapToItem(tabList.contentItem, mouse.x, mouse.y)
                                        tabSlot.didDrag = false
                                        tabStrip.targetIndex = index
                                        tabStrip.pointerX = p.x
                                        tabStrip.pressX = p.x
                                        tabStrip.dragOffset = p.x - tabSlot.x
                                        tabStrip.dragWidth = tabSlot.width
                                        tabStrip.dragMoved = false
                                        tabStrip.shiftAnim = true
                                        tabStrip.dragIndex = index
                                    }
                                    onPositionChanged: (mouse) => {
                                        if (tabStrip.dragIndex !== index
                                                || (mouse.buttons & Qt.LeftButton) === 0)
                                            return
                                        var p = tabMouse.mapToItem(tabList.contentItem, mouse.x, mouse.y)
                                        if (!tabStrip.dragMoved
                                                && Math.abs(p.x - tabStrip.pressX) > 4)
                                            tabStrip.dragMoved = true
                                        if (tabStrip.dragMoved) {
                                            tabStrip.pointerX = p.x
                                            tabStrip.targetIndex = targetAt(p.x)
                                            tabSlot.didDrag = true
                                        }
                                    }
                                    onReleased: (mouse) => {
                                        if (mouse.button !== Qt.LeftButton
                                                || tabStrip.dragIndex !== index)
                                            return
                                        var wasDragging = tabStrip.dragMoved
                                        var target = tabStrip.targetIndex
                                        var gp = tabMouse.mapToGlobal(mouse.x, mouse.y)
                                        var stripBottom = tabStrip.mapToGlobal(0, tabStrip.height).y
                                        // Cut the Behavior first so clearing dragIndex
                                        // cannot leave a running OutBack on siblings.
                                        tabStrip.shiftAnim = false
                                        tabStrip.dragIndex = -1
                                        tabStrip.targetIndex = -1
                                        tabStrip.dragMoved = false
                                        if (!wasDragging) {
                                            browser.selectTab(index)
                                            return
                                        }
                                        var outside = gp.y > stripBottom + 40 || gp.x < win.x - 4
                                            || gp.x > win.x + win.width + 4
                                            || gp.y > win.y + win.height
                                        if (outside)
                                            browser.detachTab(index, gp.x, gp.y)
                                        else if (target >= 0 && target !== index)
                                            browser.moveTab(index, target)
                                    }
                                    onClicked: (mouse) => {
                                        if (mouse.button === Qt.MiddleButton)
                                            browser.closeTab(index)
                                    }
                                }
    
                                // Declared after tabMouse so it receives clicks on
                                // top (the old layout had the full-tab MouseArea
                                // last, which swallowed every close click).
                                Rectangle {
                                    id: closeBtn
                                    width: 20
                                    height: 20
                                    radius: Expressive.shapeFull
                                    x: tabSlot.iconOnly ? Math.round((tabSlot.width - 20) / 2)
                                        : tabSlot.width - 20 - 6
                                    anchors.verticalCenter: parent.verticalCenter
                                    visible: tabSlot.iconOnly
                                        ? tabSlot.hovered
                                        : (model.active || tabSlot.hovered)
                                    color: closeMouse.containsMouse ? Expressive.hover : "transparent"
    
                                    Text {
                                        anchors.centerIn: parent
                                        text: "\uE8BB"
                                        color: Expressive.content
                                        font.family: "Segoe MDL2 Assets"
                                        font.pixelSize: 10
                                    }
                                    MouseArea {
                                        id: closeMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        onPressed: tabStrip.hideTabTip()
                                        onClicked: browser.closeTab(index)
                                    }
                                }
                            }
                        }
                    }
    
                    // Single shared indicator: slides to the active tab's slot
                    // when the page switches instead of popping in per-delegate.
                    // The outer layer follows scrollX in content coordinates
                    // (instant) while the bar itself animates between slots.
                    Item {
                        id: activeIndicatorLayer
                        readonly property var tabs: browser ? browser.tabs : []
                        readonly property int activeIndex: browser ? browser.activeTabIndex : -1
                        readonly property bool activeLoading: {
                            var i = activeIndex
                            return i >= 0 && i < tabs.length && !!tabs[i].loading
                        }
                        visible: activeIndex >= 0 && activeIndex < tabModel.count
                            && !activeLoading
                        x: -tabStrip.scrollX
                        y: 4 + 32 - 3
                        width: tabList.contentWidth
                        height: 3
    
                        Rectangle {
                            id: activeTabIndicator
                            x: Math.max(0, activeIndicatorLayer.activeIndex)
                                * (tabStrip.tabWidth + tabStrip.tabSpacing) + 8
                            y: 0
                            width: Math.max(8, tabStrip.tabWidth - 16)
                            height: 3
                            radius: Expressive.shapeFull
                            color: Expressive.primary
                            Behavior on x {
                                enabled: !win.reduced
                                NumberAnimation {
                                    duration: 200
                                    easing.type: Easing.OutCubic
                                }
                            }
                            Behavior on width {
                                enabled: !win.reduced
                                NumberAnimation {
                                    duration: 200
                                    easing.type: Easing.OutCubic
                                }
                            }
                        }
                    }
                }

                // Subtle edge scroll affordances, only while tabs overflow
                // (same affordance as Tender's taskbar).
                Item {
                    id: scrollLeftButton
                    visible: tabStrip.canScroll && tabStrip.scrollX > 0.5
                    x: 0
                    width: tabStrip.scrollArrowSlot
                    height: parent.height
                    z: 40

                    Rectangle {
                        anchors.centerIn: parent
                        width: 20
                        height: 28
                        radius: 10
                        color: Expressive.withAlpha(Expressive.content,
                            leftScrollMouse.containsMouse ? 0.18 : 0.08)

                        Text {
                            anchors.centerIn: parent
                            text: "\uE76B"
                            color: Expressive.content
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 10
                        }
                    }

                    MouseArea {
                        id: leftScrollMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onPressed: tabStrip.hideTabTip()
                        onClicked: tabStrip.scrollBy(-Math.max(120, tabStrip.viewportWidth * 0.5))
                    }
                }

                Item {
                    id: scrollRightButton
                    visible: tabStrip.canScroll && tabStrip.scrollX < tabStrip.maxScroll - 0.5
                    x: parent.width - width
                    width: tabStrip.scrollArrowSlot
                    height: parent.height
                    z: 40

                    Rectangle {
                        anchors.centerIn: parent
                        width: 20
                        height: 28
                        radius: 10
                        color: Expressive.withAlpha(Expressive.content,
                            rightScrollMouse.containsMouse ? 0.18 : 0.08)

                        Text {
                            anchors.centerIn: parent
                            text: "\uE76C"
                            color: Expressive.content
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 10
                        }
                    }

                    MouseArea {
                        id: rightScrollMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onPressed: tabStrip.hideTabTip()
                        onClicked: tabStrip.scrollBy(Math.max(120, tabStrip.viewportWidth * 0.5))
                    }
                }
            }

            Rectangle {
                id: newTabBtn
                width: 32
                height: 32
                anchors.right: winControls.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                radius: Expressive.shapeMd
                color: newTabMouse.containsMouse ? Expressive.hover : "transparent"
                Text {
                    anchors.centerIn: parent
                    text: "\uE710"
                    color: Expressive.content
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 14
                }
                MouseArea {
                    id: newTabMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onPressed: win.blurChromeInputs()
                    onClicked: browser.newTab("")
                }
            }

            // Highlight + hint while a dragged link hovers the tab strip.
            Rectangle {
                visible: browser ? browser.linkDropHover : false
                anchors.fill: parent
                z: 40
                radius: Expressive.shapeMd
                color: Expressive.withAlpha(Expressive.primary, 0.18)
                border.width: 2
                border.color: Expressive.primary
                enabled: false
                Text {
                    anchors.centerIn: parent
                    text: "松开以在新标签页打开链接"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: 13
                    font.weight: Font.Medium
                }
            }

            Row {
                id: winControls
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2

                WinButton {
                    glyph: "\uE921"
                    onClicked: win.minimizeWindow()
                }
                WinButton {
                    glyph: win.isMaximized ? "\uE923" : "\uE922"
                    onClicked: win.toggleMaximize()
                }
                WinButton {
                    glyph: "\uE8BB"
                    close: true
                    onClicked: win.requestClose()
                }
            }
        }

        // ---- toolbar (52) ----
        Item {
            id: toolbar
            objectName: "toolbar"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: tabStrip.bottom
            height: win.toolbarHeight

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.AllButtons
                onPressed: win.blurChromeInputs()
            }

            Row {
                id: navLeft
                anchors.left: parent.left
                anchors.leftMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                NavButton {
                    glyph: "\uE72B"
                    active: browser ? browser.canGoBack : false
                    tooltip: "后退"
                    onClicked: browser.goBack()
                }
                NavButton {
                    glyph: "\uE72A"
                    active: browser ? browser.canGoForward : false
                    tooltip: "前进"
                    onClicked: browser.goForward()
                }
                NavButton {
                    glyph: browser && browser.loading ? "\uE711" : "\uE72C"
                    tooltip: browser && browser.loading ? "停止" : "刷新"
                    onClicked: {
                        if (browser.loading)
                            browser.stopLoading()
                        else
                            browser.reload()
                    }
                }
            }

            Rectangle {
                id: omnibox
                objectName: "omnibox"
                anchors.left: navLeft.right
                anchors.leftMargin: 8
                anchors.right: toolbarActions.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                height: 34
                radius: Expressive.shapeLg
                color: omniboxInput.activeFocus ? Expressive.surfaceContainerHighest
                                                : Expressive.surfaceContainerHigh
                border.width: omniboxInput.activeFocus ? 2 : 1
                border.color: omniboxInput.activeFocus ? Expressive.primary : Expressive.outlineVariant

                Text {
                    id: urlIcon
                    anchors.left: parent.left
                    anchors.leftMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: {
                        var u = browser ? browser.url : ""
                        if (u.indexOf("https://") === 0)
                            return "\uE72E"
                        if (u.indexOf("breezer://") === 0)
                            return "\uE774"
                        return "\uE774"
                    }
                    color: Expressive.contentVariant
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 14
                }

                TextInput {
                    id: omniboxInput
                    anchors.left: urlIcon.right
                    anchors.leftMargin: 8
                    anchors.right: starBtn.left
                    anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    verticalAlignment: TextInput.AlignVCenter
                    color: Expressive.content
                    selectionColor: Expressive.primaryContainer
                    selectedTextColor: Expressive.contentPrimaryContainer
                    font.family: Expressive.fontFamily
                    font.pixelSize: 14
                    clip: true
                    selectByMouse: true
                    text: win.displayUrl(browser ? browser.url : "", false)
                    onAccepted: {
                        var t = text
                        omniboxPopup.close(true)
                        browser.navigateRequested(t)
                    }
                    onActiveFocusChanged: {
                        if (activeFocus) {
                            text = win.displayUrl(browser.url, true)
                            selectAll()
                            omniboxPopup.refresh("")
                            if (browser)
                                browser.warmUpActiveEngine()
                        } else {
                            text = win.displayUrl(browser.url, false)
                            omniboxPopup.open = false
                        }
                    }
                    onTextEdited: {
                        omniboxDebounce.restart()
                    }
                    Keys.onPressed: (event) => {
                        if ((event.modifiers & Qt.ControlModifier) !== 0
                                && !(event.modifiers & Qt.AltModifier)) {
                            if (event.key === Qt.Key_A) {
                                selectAll()
                                event.accepted = true
                                return
                            }
                            if (event.key === Qt.Key_C) {
                                copy()
                                event.accepted = true
                                return
                            }
                            if (event.key === Qt.Key_X) {
                                cut()
                                event.accepted = true
                                return
                            }
                            if (event.key === Qt.Key_V) {
                                paste()
                                event.accepted = true
                                return
                            }
                        }
                        if (event.key === Qt.Key_Down) {
                            if (omniboxPopup.visible) {
                                omniboxPopup.move(1)
                                event.accepted = true
                            }
                        } else if (event.key === Qt.Key_Up) {
                            if (omniboxPopup.visible) {
                                omniboxPopup.move(-1)
                                event.accepted = true
                            }
                        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                            if (omniboxPopup.visible && omniboxPopup.current()) {
                                omniboxPopup.activate((event.modifiers & Qt.AltModifier) !== 0)
                            } else {
                                var t = omniboxInput.text
                                omniboxPopup.close(true)
                                browser.navigateRequested(t)
                            }
                            event.accepted = true
                        } else if (event.key === Qt.Key_Tab) {
                            var row = omniboxPopup.current()
                            if (row) {
                                omniboxInput.text = row["url"] || omniboxInput.text
                                omniboxInput.selectAll()
                                omniboxPopup.refresh(omniboxInput.text)
                                event.accepted = true
                            }
                        } else if (event.key === Qt.Key_Escape) {
                            omniboxPopup.close(true)
                            event.accepted = true
                        }
                    }
                }
                Timer {
                    id: omniboxDebounce
                    interval: 150
                    repeat: false
                    onTriggered: omniboxPopup.refresh(omniboxInput.text)
                }

                Rectangle {
                    id: starBtn
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    width: 26
                    height: 26
                    radius: Expressive.shapeFull
                    color: starMouse.containsMouse ? Expressive.hover : "transparent"

                    Text {
                        anchors.centerIn: parent
                        text: browser && browser.isBookmarked ? "\uE735" : "\uE734"
                        color: browser && browser.isBookmarked ? Expressive.primary : Expressive.contentVariant
                        font.family: "Segoe MDL2 Assets"
                        font.pixelSize: 14
                    }
                    MouseArea {
                        id: starMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onPressed: win.blurChromeInputs()
                        onClicked: browser.openBookmarkDialog()
                    }
                }
            }

            Row {
                id: toolbarActions
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2

                NavButton {
                    glyph: "\uE896"
                    tooltip: "传输"
                    badge: browser ? browser.activeDownloadCount : 0
                    onClicked: browser.toggleTransferPanel()
                }
                NavButton {
                    id: menuButton
                    glyph: "\uE712"
                    tooltip: "菜单"
                    onClicked: {
                        // Qt.Popup auto-closes on an outside press and can still
                        // deliver the click here; consume that click instead of
                        // immediately reopening (real toggle semantics).
                        if (mainMenu.visible) {
                            mainMenu.visible = false
                            return
                        }
                        if (Date.now() - mainMenu.lastClosedAt < 300) {
                            mainMenu.lastClosedAt = 0
                            return
                        }
                        win.blurChromeInputs(false)
                        mainMenu.popup()
                    }
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Expressive.outlineVariant
            }
        }

        // ---- find bar (44, layout-in) ----
        Rectangle {
            id: findBar
            objectName: "findBar"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: toolbar.bottom
            height: win.findBarHeight
            visible: win.findRevealProgress > 0.001
            opacity: win.findRevealProgress
            color: Expressive.surfaceContainer

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Expressive.outlineVariant
            }

            Row {
                anchors.left: parent.left
                anchors.leftMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6

                Rectangle {
                    width: 280
                    height: 32
                    radius: Expressive.shapeSm
                    color: Expressive.surfaceContainerHigh
                    border.width: findInput.activeFocus ? 2 : 1
                    border.color: findInput.activeFocus ? Expressive.primary
                        : (browser && browser.findQuery.length > 0 && browser.findMatchCount === 0
                           ? Expressive.error : Expressive.outlineVariant)

                    TextInput {
                        id: findInput
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        verticalAlignment: TextInput.AlignVCenter
                        color: Expressive.content
                        selectionColor: Expressive.primaryContainer
                        selectedTextColor: Expressive.contentPrimaryContainer
                        font.family: Expressive.fontFamily
                        font.pixelSize: 13
                        clip: true
                        onTextEdited: {
                            findDebounce.restart()
                        }
                        Keys.onReturnPressed: (event) => {
                            findDebounce.stop()
                            browser.setFindQuery(text)
                            if (event.modifiers & Qt.ShiftModifier)
                                browser.findPrev()
                            else
                                browser.findNext()
                            event.accepted = true
                        }
                        Keys.onEscapePressed: {
                            browser.closeFind()
                        }
                    }
                    Timer {
                        id: findDebounce
                        interval: 150
                        repeat: false
                        onTriggered: browser.setFindQuery(findInput.text)
                    }
                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        visible: findInput.text.length === 0
                        text: "在页面中查找"
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: 13
                    }
                }

                Text {
                    width: 64
                    horizontalAlignment: Text.AlignHCenter
                    text: browser && browser.findQuery.length > 0
                        ? (browser.findMatchCount > 0
                           ? (browser.findActiveIndex + 1) + "/" + browser.findMatchCount
                           : "无结果")
                        : ""
                    color: browser && browser.findQuery.length > 0 && browser.findMatchCount === 0
                        ? Expressive.error : Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                }

                Rectangle {
                    width: 32
                    height: 32
                    radius: Expressive.shapeMd
                    color: caseMouse.containsMouse ? Expressive.hover : "transparent"
                    Text {
                        anchors.centerIn: parent
                        text: "Aa"
                        color: browser && browser.findMatchCase ? Expressive.primary : Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }
                    MouseArea {
                        id: caseMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: browser.setFindMatchCase(!browser.findMatchCase)
                    }
                }

                FindNavButton { glyph: "\uE70E"; onClicked: browser.findPrev() }
                FindNavButton { glyph: "\uE70D"; onClicked: browser.findNext() }
                FindNavButton { glyph: "\uE8BB"; onClicked: browser.closeFind() }
            }
        }

    }

    // ---- left bookmarks rail (hover-revealed tool window) ------------------
    // Hover strip over the QML frame inset along the left edge. Over the
    // WebView2 child HWND the injected page probe reports the same proximity
    // through ShellController::contentEdgeHover (maximized windows have no
    // frame inset, so that bridge is what makes the rail reachable there).
    Item {
        id: barRevealTrigger
        x: 0
        y: win.barY
        width: 8
        height: Math.max(0, win.height - win.barY - win.frameInset)
        enabled: win.barAvailable
        // Above the WindowShell resize grips (z 850): HoverHandler is passive
        // so edge resizing underneath keeps receiving the press/drag.
        z: 900

        HoverHandler {
            id: barTriggerHover
            onHoveredChanged: {
                if (hovered) {
                    win.bookmarksBarRevealed = true
                    hideBarTimer.stop()
                } else if (win.barVisible) {
                    hideBarTimer.restart()
                }
            }
        }
    }
    Timer {
        id: hideBarTimer
        interval: 380
        repeat: false
        onTriggered: {
            if (!barTriggerHover.hovered && !barHover.hovered && !win.edgeHover
                    && !folderMenu.visible)
                win.bookmarksBarRevealed = false
        }
    }

    Window {
        id: bookmarkBarWindow
        objectName: "bookmarkBar"
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus | Qt.NoDropShadowWindowHint
        transientParent: win
        color: "transparent"
        width: 220
        height: Math.max(44, Math.min(Math.max(80, win.height - win.barY - win.frameInset - 20),
                                      barCol.implicitHeight + 12))
        x: Math.round(win.x + win.frameInset)
        y: Math.round(win.y + win.barY + 6)
        visible: win.barVisible && win.showChrome
                 && win.visibility !== Window.Minimized
        onVisibleChanged: if (visible) barPop.start()
        PopFade {
            id: barPop
            target: barCard
            reduced: win.reduced
            duration: 160
            fromScale: 0.96
        }

        Rectangle {
            id: barCard
            anchors.fill: parent
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainerHigh
            border.width: 1
            border.color: Expressive.glassBorder
            clip: true

            HoverHandler {
                id: barHover
                onHoveredChanged: {
                    if (hovered) {
                        win.bookmarksBarRevealed = true
                        hideBarTimer.stop()
                    } else if (win.barVisible) {
                        hideBarTimer.restart()
                    }
                }
            }

            Flickable {
                id: barFlick
                anchors.fill: parent
                anchors.margins: 5
                contentWidth: width
                contentHeight: barCol.implicitHeight
                interactive: contentHeight > height
                boundsBehavior: Flickable.StopAtBounds
                clip: true

                Column {
                    id: barCol
                    width: barFlick.width
                    spacing: 2

                    Repeater {
                        model: browser ? browser.bookmarksBar : []
                        delegate: Rectangle {
                            id: barItem
                            width: barCol.width
                            height: 32
                            radius: Expressive.shapeMd
                            color: barMouse.containsMouse ? Expressive.hover : "transparent"

                            Text {
                                id: barIcon
                                anchors.left: parent.left
                                anchors.leftMargin: 10
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.type === "folder" ? "\uE8B7" : "\uE7C3"
                                color: Expressive.contentVariant
                                font.family: "Segoe MDL2 Assets"
                                font.pixelSize: 14
                            }
                            Text {
                                anchors.left: barIcon.right
                                anchors.leftMargin: 8
                                anchors.right: parent.right
                                anchors.rightMargin: 10
                                anchors.verticalCenter: parent.verticalCenter
                                text: modelData.title
                                color: Expressive.content
                                font.family: Expressive.fontFamily
                                font.pixelSize: 13
                                elide: Text.ElideRight
                            }
                            MouseArea {
                                id: barMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: {
                                    win.blurChromeInputs(false)
                                    if (modelData.type === "folder") {
                                        if (folderMenu.visible && folderMenu.folderId === modelData.id) {
                                            folderMenu.visible = false
                                            return
                                        }
                                        if (Date.now() - folderMenu.lastClosedAt < 300
                                                && folderMenu.folderId === modelData.id) {
                                            folderMenu.lastClosedAt = 0
                                            return
                                        }
                                        var p = barItem.mapToGlobal(barItem.width + 6, 0)
                                        folderMenu.openFor(modelData.id, p.x, p.y)
                                    } else {
                                        browser.newTab(modelData.url)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- content rect (inset by the frame grip so WebView2 never covers the
    // left/right/bottom resize handles; 0 when maximized/snapped/fullscreen) ----
    Item {
        id: contentArea
        objectName: "contentArea"
        x: win.frameInset
        y: win.showChrome ? win.chromeHeight : 0
        width: Math.max(0, win.width - win.frameInset * 2)
        height: Math.max(0, win.height - y - win.frameInset)

        onXChanged: win.reportGeometry()
        onYChanged: win.reportGeometry()
        onWidthChanged: win.reportGeometry()
        onHeightChanged: win.reportGeometry()

        Loader {
            anchors.fill: parent
            active: win.internalPage !== ""
            visible: win.internalPage !== ""
            sourceComponent: win.internalPage === "newtab" ? newTabComp
                : win.internalPage === "settings" ? settingsComp
                : win.internalPage === "downloads" ? downloadsComp
                : win.internalPage === "routing" ? routingComp
                : win.internalPage === "history" ? historyComp
                : win.internalPage === "bookmarks" ? bookmarksComp
                : win.internalPage === "diagnostics" ? diagnosticsComp
                : win.internalPage === "error" ? errorComp
                : win.internalPage === "view-source" ? viewSourceComp
                : null
        }

        // Opaque loading fallback while the tab's WebView2 controller is
        // still starting (cold start). As soon as the controller is ready the
        // engine is shown and the page paints progressively; the fallback is
        // removed at controller-ready, not at NavigationCompleted.
        Rectangle {
            id: webLoadingFallback
            objectName: "webLoadingFallback"
            anchors.fill: parent
            visible: win.internalPage === "" && win.contentPending
            color: Expressive.surface
            property int dotPhase: 0

            Timer {
                interval: 260
                repeat: true
                running: webLoadingFallback.visible && !win.reduced
                onTriggered: webLoadingFallback.dotPhase = (webLoadingFallback.dotPhase + 1) % 3
            }

            Column {
                anchors.centerIn: parent
                width: Math.min(520, parent.width - 96)
                spacing: 12

                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 8
                    Repeater {
                        model: 3
                        Rectangle {
                            width: 8
                            height: 8
                            radius: 4
                            color: Expressive.primary
                            opacity: {
                                var p = webLoadingFallback.dotPhase
                                if (index === p)
                                    return 1.0
                                if (index === (p + 2) % 3)
                                    return 0.6
                                return 0.3
                            }
                            Behavior on opacity {
                                enabled: !win.reduced
                                NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                            }
                        }
                    }
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                    text: browser && browser.title.length > 0 ? browser.title : "正在加载…"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: 15
                    font.weight: Font.Medium
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideMiddle
                    text: browser ? browser.url : ""
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                }
            }
        }
    }

    Component { id: newTabComp; NewTabPage {} }
    Component { id: settingsComp; SettingsPage {} }
    Component { id: downloadsComp; DownloadsPage {} }
    Component { id: routingComp; RoutingPage {} }
    Component { id: historyComp; HistoryPage {} }
    Component { id: bookmarksComp; BookmarksPage {} }
    Component { id: diagnosticsComp; DiagnosticsPage {} }
    Component { id: errorComp; ErrorPage {} }
    Component { id: viewSourceComp; ViewSourcePage {} }

    // ---- omnibox suggestions popup (separate non-focusable tool window above WebView2) ----
    Window {
        id: omniboxPopup
        objectName: "omniboxPopup"
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus | Qt.WindowStaysOnTopHint | Qt.NoDropShadowWindowHint
        transientParent: win
        color: "transparent"
        visible: open && rows.length > 0
        width: Math.min(640, Math.max(omnibox.width, 420), win.width - 8)
        height: visible ? Math.min(rows.length * 40, 420) + 40 : 0

        property var rows: []
        property int selected: 0
        property bool open: false
        property string lastQuery: ""
        property string lastInput: ""

        onVisibleChanged: {
            if (visible)
                omniPop.start()
        }
        PopFade {
            id: omniPop
            target: omniCard
            reduced: win.reduced
            duration: 150
        }

        function updatePosition() {
            var p = omnibox.mapToGlobal(0, omnibox.height + 6)
            var maxX = win.x + win.width - width - 8
            x = Math.max(win.x + 8, Math.min(Math.round(p.x), maxX))
            y = Math.round(p.y)
        }
        function refresh(query) {
            var trimmed = (query || "").trim()
            lastInput = trimmed
            lastQuery = trimmed.indexOf("?") === 0 ? trimmed.substring(1).trim() : trimmed
            rows = browser ? browser.omniboxSuggestions(query) : []
            selected = 0
            open = rows.length > 0 && omniboxInput.activeFocus
            if (open)
                updatePosition()
            popupList.positionViewAtBeginning()
            if (browser)
                browser.requestOmniboxSuggestions(query || "")
        }
        function applyRemote(query, remoteRows) {
            if (!remoteRows || remoteRows.length === 0)
                return
            if (query !== lastQuery)
                return
            if ((omniboxInput.text || "").trim() !== lastInput)
                return
            var base = []
            var seen = {}
            for (var i = 0; i < rows.length; ++i) {
                var r = rows[i]
                if ((r["kind"] || "") === "suggest")
                    continue
                base.push(r)
                if (r["url"])
                    seen[r["url"]] = true
            }
            var extra = []
            for (var j = 0; j < remoteRows.length; ++j) {
                var s = remoteRows[j]
                if (!s || !s["url"] || seen[s["url"]])
                    continue
                seen[s["url"]] = true
                extra.push(s)
            }
            var room = 11 - base.length
            if (extra.length === 0 || room <= 0)
                return
            if (extra.length > room)
                extra = extra.slice(0, room)
            rows = base.concat(extra)
            if (selected >= rows.length)
                selected = rows.length - 1
            if (open)
                updatePosition()
        }
        function move(delta) {
            if (rows.length === 0)
                return
            selected = (selected + delta + rows.length) % rows.length
            popupList.positionViewAtIndex(selected, ListView.Contain)
        }
        function current() {
            return (selected >= 0 && selected < rows.length) ? rows[selected] : null
        }
        function activate(newTab) {
            var row = current()
            if (!row)
                return
            var kind = row["kind"] || ""
            var url = row["url"] || ""
            var ti = row["tabIndex"]
            if (kind === "tab" && !newTab)
                browser.selectTab(ti)
            else
                browser.openSuggestion(kind, url, ti, newTab, row["title"] || "")
            close(true)
        }
        function close(blur) {
            open = false
            if (blur) {
                omniboxInput.text = win.displayUrl(browser.url, false)
                omniboxInput.focus = false
            }
        }

        Rectangle {
            id: omniCard
            anchors.fill: parent
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainer
            border.width: 1
            border.color: Expressive.glassBorder
            clip: true

            ListView {
                id: popupList
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: 6
                anchors.rightMargin: 6
                anchors.top: parent.top
                anchors.topMargin: 6
                height: Math.min(contentHeight, 420)
                interactive: contentHeight > height
                boundsBehavior: Flickable.StopAtBounds
                clip: true
                model: omniboxPopup.rows

                delegate: Rectangle {
                    width: popupList.width
                    height: 40
                    radius: Expressive.shapeMd
                    color: index === omniboxPopup.selected
                        ? Expressive.primaryContainer
                        : (rowMouse.containsMouse ? Expressive.hover : "transparent")

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 14
                        anchors.verticalCenter: parent.verticalCenter
                        text: {
                            var k = modelData["kind"]
                            if (k === "search" || k === "suggest" || k === "searchhistory")
                                return "\uE721"
                            if (k === "bookmark")
                                return "\uE734"
                            if (k === "history")
                                return "\uE81C"
                            if (k === "closed")
                                return "\uE7A7"
                            return "\uE7C3"
                        }
                        color: index === omniboxPopup.selected
                            ? Expressive.contentPrimaryContainer : Expressive.contentVariant
                        font.family: "Segoe MDL2 Assets"
                        font.pixelSize: 14
                    }
                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 40
                        anchors.right: subText.left
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData["title"] || modelData["url"] || ""
                        color: index === omniboxPopup.selected
                            ? Expressive.contentPrimaryContainer : Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 14
                        elide: Text.ElideRight
                    }
                    Text {
                        id: subText
                        anchors.right: parent.right
                        anchors.rightMargin: 14
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData["subtitle"] || ""
                        color: index === omniboxPopup.selected
                            ? Expressive.contentPrimaryContainer : Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: 12
                    }
                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: (mouse) => {
                            omniboxPopup.selected = index
                            omniboxPopup.activate((mouse.modifiers & Qt.AltModifier) !== 0)
                        }
                    }
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.leftMargin: 1
                anchors.rightMargin: 1
                anchors.bottomMargin: 1
                height: 33
                radius: Expressive.shapeLg - 1
                color: Expressive.surfaceContainer

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    height: 1
                    color: Expressive.outlineVariant
                }
                Text {
                    anchors.centerIn: parent
                    text: "↑↓ 选择 · Enter 打开 · Alt+Enter 新标签 · Tab 补全"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 11
                }
            }
        }
    }

    // ---- main menu (separate popup window) ----
    Window {
        id: mainMenu
        objectName: "menuWindow"
        flags: Qt.Popup | Qt.FramelessWindowHint | Qt.NoDropShadowWindowHint
        color: "transparent"
        width: 300
        height: menuCol.implicitHeight + 12
        property double lastClosedAt: 0

        function close() {
            visible = false
        }
        onVisibleChanged: {
            if (visible)
                mainMenuPop.start()
            else
                lastClosedAt = Date.now()
        }
        PopFade {
            id: mainMenuPop
            target: mainMenuCard
            reduced: win.reduced
            duration: 150
        }
        function popup() {
            var p = menuButton.mapToGlobal(0, menuButton.height + 4)
            x = Math.min(p.x, Math.max(0, win.x + win.width - width - 8))
            y = p.y
            visible = true
            requestActivate()
        }

        Rectangle {
            id: mainMenuCard
            anchors.fill: parent
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainerHigh
            border.width: 1
            border.color: Expressive.glassBorder

            Column {
                id: menuCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 6
                spacing: 2

                Item {
                    width: menuCol.width - 12
                    height: 38

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: "缩放"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 14
                    }

                    Row {
                        anchors.right: parent.right
                        anchors.rightMargin: 2
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2

                        MenuIconButton {
                            glyph: "\uE738"
                            onClicked: browser.zoomOut()
                        }
                        Text {
                            width: 52
                            height: 32
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            text: (browser ? browser.zoomPercent : 100) + "%"
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: 13
                        }
                        MenuIconButton {
                            glyph: "\uE710"
                            onClicked: browser.zoomIn()
                        }
                        MenuIconButton {
                            glyph: browser && browser.fullScreen ? "\uE73F" : "\uE740"
                            onClicked: {
                                mainMenu.visible = false
                                browser.toggleFullScreen()
                            }
                        }
                    }
                }

                Rectangle {
                    width: menuCol.width - 12
                    height: 1
                    color: Expressive.outlineVariant
                }

                MenuRow {
                    width: menuCol.width - 12
                    glyph: "\uE710"
                    text: "新标签页"
                    shortcut: "Ctrl+T"
                    onClicked: {
                        mainMenu.visible = false
                        browser.newTab("")
                    }
                }
                MenuRow {
                    width: menuCol.width - 12
                    glyph: "\uE8A7"
                    text: "新窗口"
                    shortcut: "Ctrl+N"
                    onClicked: {
                        mainMenu.visible = false
                        browser.newWindow("")
                    }
                }
                Rectangle {
                    width: menuCol.width - 12
                    height: 1
                    color: Expressive.outlineVariant
                }
                MenuRow {
                    width: menuCol.width - 12
                    glyph: "\uE749"
                    text: "打印…"
                    shortcut: "Ctrl+P"
                    onClicked: {
                        mainMenu.visible = false
                        browser.printPage()
                    }
                }
                MenuRow {
                    width: menuCol.width - 12
                    glyph: "\uE943"
                    text: "查看网页源代码"
                    shortcut: "Ctrl+U"
                    onClicked: {
                        mainMenu.visible = false
                        browser.viewSource()
                    }
                }
                MenuRow {
                    width: menuCol.width - 12
                    glyph: "\uE774"
                    text: "用 Edge 打开"
                    shortcut: ""
                    onClicked: {
                        mainMenu.visible = false
                        browser.openInEdge("")
                    }
                }
                Rectangle {
                    width: menuCol.width - 12
                    height: 1
                    color: Expressive.outlineVariant
                }
                MenuRow {
                    width: menuCol.width - 12
                    glyph: "\uE896"
                    text: "下载"
                    shortcut: "Ctrl+J"
                    onClicked: {
                        mainMenu.visible = false
                        browser.openInternal("downloads")
                    }
                }
                MenuRow {
                    width: menuCol.width - 12
                    glyph: "\uE81C"
                    text: "历史"
                    shortcut: "Ctrl+H"
                    onClicked: {
                        mainMenu.visible = false
                        browser.openInternal("history")
                    }
                }
                MenuRow {
                    width: menuCol.width - 12
                    glyph: "\uE734"
                    text: "书签"
                    shortcut: ""
                    onClicked: {
                        mainMenu.visible = false
                        browser.openInternal("bookmarks")
                    }
                }
                MenuRow {
                    width: menuCol.width - 12
                    glyph: "\uE774"
                    text: "路由与代理"
                    shortcut: ""
                    onClicked: {
                        mainMenu.visible = false
                        browser.openInternal("routing")
                    }
                }
                MenuRow {
                    width: menuCol.width - 12
                    glyph: "\uE713"
                    text: "设置"
                    shortcut: ""
                    onClicked: {
                        mainMenu.visible = false
                        browser.openInternal("settings")
                    }
                }
            }
        }
    }

    // ---- bookmark folder popup: horizontal cascading tree ----
    Window {
        id: folderMenu
        objectName: "bookmarkFolderMenu"
        flags: Qt.Popup | Qt.FramelessWindowHint | Qt.NoDropShadowWindowHint
        color: "transparent"
        width: columns.length <= 1 ? 280 : (264 * columns.length + 16)
        height: Math.max(60, Math.min(420, maxColumnItems * 36 + 16))
        property int folderId: 0
        property var columns: [] // [{ folderId, items: [{type,title,id,url,...}] }]
        property double lastClosedAt: 0
        property real anchorX: 0
        property real anchorY: 0
        readonly property int maxColumnItems: {
            var m = 1
            for (var i = 0; i < columns.length; ++i)
                m = Math.max(m, columns[i].items.length)
            return m
        }
        readonly property bool allEmpty: columns.length > 0 && columns[0].items.length === 0

        function close() {
            visible = false
        }
        onVisibleChanged: {
            if (visible) {
                folderPop.start()
            } else {
                lastClosedAt = Date.now()
                columns = []
                // Closing the folder popup no longer counts as "hovering";
                // let the left rail collapse if the pointer is elsewhere.
                if (win.barVisible && !barHover.hovered && !barTriggerHover.hovered
                        && !win.edgeHover)
                    hideBarTimer.restart()
            }
        }
        PopFade {
            id: folderPop
            target: folderMenuCard
            reduced: win.reduced
            duration: 160
            fromScale: 0.96
        }
        function place(px, py) {
            var g = browser ? browser.screenAvailableGeometry(Math.round(px), Math.round(py))
                            : Qt.rect(0, 0, 1920, 1080)
            var maxX = g.x + g.width - width - 6
            var maxY = g.y + g.height - height - 6
            x = Math.round(Math.max(g.x + 6, Math.min(px, maxX)))
            y = Math.round(Math.max(g.y + 6, Math.min(py, maxY)))
        }
        function openFor(id, gx, gy) {
            folderId = id
            anchorX = gx
            anchorY = gy
            columns = [{ "folderId": id, "items": browser.bookmarksInFolder(id) }]
            place(gx, gy)
            visible = true
            requestActivate()
        }
        // parentCol is the index of the column whose item was activated; the
        // submenu appears as the next column (already-open submenu = no-op).
        function openColumn(parentCol, id) {
            if (parentCol + 1 < columns.length
                    && columns[parentCol + 1].folderId === id) {
                return
            }
            var next = columns.slice(0, parentCol + 1)
            next.push({ "folderId": id, "items": browser.bookmarksInFolder(id) })
            columns = next
            place(anchorX, anchorY)
        }
        // Opening a submenu happens only on click: each click reveals exactly
        // one next column (deeper columns are replaced, never auto-expanded).
        function activateItem(colIndex, item) {
            if (!item)
                return
            if (item.type === "folder") {
                openColumn(colIndex, item.id)
            } else {
                visible = false
                win.bookmarksBarRevealed = false
                if (item.url)
                    browser.newTab(item.url)
            }
        }

        Rectangle {
            id: folderMenuCard
            anchors.fill: parent
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainerHigh
            border.width: 1
            border.color: Expressive.glassBorder
            clip: true

            Text {
                visible: folderMenu.allEmpty
                anchors.centerIn: parent
                text: "收藏夹为空"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 13
            }

            Row {
                anchors.fill: parent
                anchors.margins: 8
                spacing: 0

                Repeater {
                    model: folderMenu.columns

                    delegate: Item {
                        id: folderColumn
                        property int columnIndex: index
                        width: 264
                        height: folderMenu.height - 16
                        opacity: 0
                        NumberAnimation {
                            id: columnFadeIn
                            target: folderColumn
                            property: "opacity"
                            from: 0
                            to: 1
                            duration: win.reduced ? 1 : 150
                            easing.type: Easing.OutCubic
                        }
                        Component.onCompleted: columnFadeIn.start()

                        Rectangle {
                            visible: folderColumn.columnIndex > 0
                            x: 0
                            y: 4
                            width: 1
                            height: parent.height - 8
                            color: Expressive.outlineVariant
                        }

                        ListView {
                            id: folderList
                            anchors.fill: parent
                            anchors.leftMargin: folderColumn.columnIndex > 0 ? 4 : 0
                            anchors.rightMargin: 4
                            clip: true
                            model: modelData.items
                            spacing: 2

                            delegate: Rectangle {
                                width: folderList.width
                                height: 34
                                radius: Expressive.shapeMd
                                color: folderItemMouse.containsMouse ? Expressive.hover : "transparent"

                                Text {
                                    anchors.left: parent.left
                                    anchors.leftMargin: 10
                                    anchors.right: modelData.type === "folder" ? arrowText.left : parent.right
                                    anchors.rightMargin: 10
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: modelData.type === "folder" ? "\uE8B7  " + modelData.title
                                                                      : modelData.title
                                    elide: Text.ElideRight
                                    color: Expressive.content
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: 14
                                }
                                Text {
                                    id: arrowText
                                    visible: modelData.type === "folder"
                                    anchors.right: parent.right
                                    anchors.rightMargin: 8
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "\uE76C"
                                    color: Expressive.contentVariant
                                    font.family: "Segoe MDL2 Assets"
                                    font.pixelSize: 10
                                }
                                MouseArea {
                                    id: folderItemMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: folderMenu.activateItem(folderColumn.columnIndex, modelData)
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // ---- page context menu (separate popup window) ----
    Window {
        id: contextMenu
        objectName: "contextMenuWindow"
        flags: Qt.Popup | Qt.FramelessWindowHint | Qt.NoDropShadowWindowHint
        color: "transparent"
        visible: browser ? browser.contextMenuVisible : false
        width: 260
        property int maxMenuHeight: 760
        height: Math.min(ctxCol.implicitHeight + 12, maxMenuHeight)
        property int selectedIndex: -1
        property var ci: browser ? browser.contextMenuInfo : ({})
        property string linkUri: ci["linkUri"] || ""
        property string imageUri: ci["imageUri"] || ""
        property string selectedText: ci["selectedText"] || ""
        property string selectedUrl: ci["selectedUrl"] || ""
        property bool hasSelection: !!ci["hasSelection"]
        property bool editable: !!ci["editable"]
        property bool canBack: !!ci["canGoBack"]
        property bool canForward: !!ci["canGoForward"]
        property bool imageLinkCandidate: imageUri.length > 0
            || /\.(png|jpe?g|gif|webp|bmp|svg|ico|avif|apng|jfif|tiff?)(\?|#|$)/i.test(linkUri)

        function menuItems() {
            var out = []
            for (var i = 0; i < ctxCol.children.length; ++i) {
                var c = ctxCol.children[i]
                if (c.isMenuItem && c.visible && c.itemEnabled)
                    out.push(c)
            }
            return out
        }
        function resetSelection() {
            var list = menuItems()
            for (var i = 0; i < list.length; ++i)
                list[i].selected = false
            selectedIndex = -1
        }
        function moveSelection(delta) {
            var list = menuItems()
            if (list.length === 0)
                return
            if (selectedIndex >= 0 && selectedIndex < list.length)
                list[selectedIndex].selected = false
            var next = selectedIndex + delta
            if (next < 0)
                next = list.length - 1
            if (next >= list.length)
                next = 0
            selectedIndex = next
            list[next].selected = true
            var top = list[next].y
            var bottom = top + list[next].height
            if (top < ctxFlick.contentY)
                ctxFlick.contentY = top
            else if (bottom > ctxFlick.contentY + ctxFlick.height)
                ctxFlick.contentY = bottom - ctxFlick.height
        }
        function activateSelection() {
            var list = menuItems()
            if (selectedIndex >= 0 && selectedIndex < list.length)
                list[selectedIndex].clicked()
        }
        function placeMenu() {
            if (!browser)
                return
            var px = browser.contextMenuX
            var py = browser.contextMenuY
            var g = browser.screenAvailableGeometry(Math.round(px), Math.round(py))
            maxMenuHeight = Math.max(160, g.height - 12)
            var w = width
            x = Math.round(Math.max(g.x + 4, Math.min(px, g.x + g.width - w - 4)))
            y = Math.round(Math.max(g.y + 4, Math.min(py, g.y + g.height - height - 4)))
        }

        onVisibleChanged: {
            if (visible) {
                resetSelection()
                ctxPop.start()
                Qt.callLater(placeMenu)
            } else {
                resetSelection()
                if (browser && browser.contextMenuVisible)
                    browser.closeContextMenu()
            }
        }
        PopFade {
            id: ctxPop
            target: ctxCard
            reduced: win.reduced
            duration: 140
            fromScale: 0.96
        }
        onCiChanged: if (visible) Qt.callLater(placeMenu)
        onHeightChanged: if (visible) Qt.callLater(placeMenu)
        Shortcut { sequence: "Esc"; enabled: contextMenu.visible; onActivated: browser.closeContextMenu() }
        Shortcut { sequence: "Up"; enabled: contextMenu.visible; onActivated: contextMenu.moveSelection(-1) }
        Shortcut { sequence: "Down"; enabled: contextMenu.visible; onActivated: contextMenu.moveSelection(1) }
        Shortcut { sequence: "Return"; enabled: contextMenu.visible; onActivated: contextMenu.activateSelection() }
        Shortcut { sequence: "Enter"; enabled: contextMenu.visible; onActivated: contextMenu.activateSelection() }

        Rectangle {
            id: ctxCard
            anchors.fill: parent
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainerHigh
            border.width: 1
            border.color: Expressive.glassBorder
            clip: true

            Flickable {
                id: ctxFlick
                anchors.fill: parent
                anchors.margins: 6
                contentWidth: width
                contentHeight: ctxCol.implicitHeight
                interactive: contentHeight > height
                boundsBehavior: Flickable.StopAtBounds
                clip: true

            Column {
                id: ctxCol
                width: ctxFlick.width
                spacing: 2

                MenuRow {
                    visible: contextMenu.linkUri.length > 0
                    width: ctxCol.width - 12
                    text: "在新标签页中打开链接"
                    onClicked: browser.contextOpenLinkNewTab()
                }
                MenuRow {
                    visible: contextMenu.linkUri.length > 0
                    width: ctxCol.width - 12
                    text: "在新窗口中打开链接"
                    onClicked: browser.contextOpenLinkNewWindow()
                }
                MenuRow {
                    visible: contextMenu.linkUri.length > 0
                    width: ctxCol.width - 12
                    text: "复制链接地址"
                    onClicked: browser.contextCopyLink()
                }
                MenuRow {
                    visible: contextMenu.linkUri.length > 0
                    width: ctxCol.width - 12
                    text: "复制链接文字"
                    onClicked: browser.contextCopyLinkText()
                }
                Rectangle {
                    visible: contextMenu.linkUri.length > 0
                    width: ctxCol.width - 12
                    height: 1
                    color: Expressive.outlineVariant
                }
                MenuRow {
                    visible: contextMenu.imageUri.length > 0
                    width: ctxCol.width - 12
                    text: "在新标签页中打开图片"
                    onClicked: browser.contextOpenImageNewTab()
                }
                MenuRow {
                    visible: contextMenu.imageUri.length > 0
                    width: ctxCol.width - 12
                    text: "复制图片地址"
                    onClicked: browser.contextCopyImageUrl()
                }
                MenuRow {
                    visible: contextMenu.imageLinkCandidate
                    width: ctxCol.width - 12
                    glyph: "\uE74E"
                    text: "另存到…"
                    onClicked: browser.openImageSaveDialog()
                }
                Rectangle {
                    visible: contextMenu.imageLinkCandidate
                    width: ctxCol.width - 12
                    height: 1
                    color: Expressive.outlineVariant
                }
                MenuRow {
                    visible: contextMenu.hasSelection && contextMenu.selectedText.trim().length > 0
                    width: ctxCol.width - 12
                    glyph: "\uE721"
                    text: "搜索选中内容"
                    onClicked: browser.contextSearchSelection()
                }
                MenuRow {
                    visible: contextMenu.editable
                    width: ctxCol.width - 12
                    glyph: "\uE72E"
                    text: "填充已保存的密码"
                    onClicked: browser.contextFillPassword()
                }
                MenuRow {
                    visible: contextMenu.selectedUrl.length > 0
                    width: ctxCol.width - 12
                    glyph: "\uE774"
                    text: "跳转到 " + contextMenu.selectedUrl
                    onClicked: browser.contextOpenSelectedUrl()
                }
                Rectangle {
                    visible: contextMenu.hasSelection || contextMenu.editable
                    width: ctxCol.width - 12
                    height: 1
                    color: Expressive.outlineVariant
                }
                MenuRow {
                    visible: contextMenu.editable || contextMenu.hasSelection
                    width: ctxCol.width - 12
                    text: "剪切"
                    shortcut: "Ctrl+X"
                    itemEnabled: contextMenu.editable
                    onClicked: browser.contextEdit("cut")
                }
                MenuRow {
                    visible: contextMenu.editable || contextMenu.hasSelection
                    width: ctxCol.width - 12
                    text: "复制"
                    shortcut: "Ctrl+C"
                    onClicked: browser.contextEdit("copy")
                }
                MenuRow {
                    visible: contextMenu.editable
                    width: ctxCol.width - 12
                    text: "粘贴"
                    shortcut: "Ctrl+V"
                    onClicked: browser.contextEdit("paste")
                }
                MenuRow {
                    visible: contextMenu.editable
                    width: ctxCol.width - 12
                    text: "全选"
                    shortcut: "Ctrl+A"
                    onClicked: browser.contextEdit("selectAll")
                }
                Rectangle {
                    visible: contextMenu.editable || contextMenu.hasSelection
                    width: ctxCol.width - 12
                    height: 1
                    color: Expressive.outlineVariant
                }
                MenuRow {
                    width: ctxCol.width - 12
                    glyph: "\uE72B"
                    text: "后退"
                    shortcut: "Alt+←"
                    itemEnabled: contextMenu.canBack
                    onClicked: browser.contextBack()
                }
                MenuRow {
                    width: ctxCol.width - 12
                    glyph: "\uE72A"
                    text: "前进"
                    shortcut: "Alt+→"
                    itemEnabled: contextMenu.canForward
                    onClicked: browser.contextForward()
                }
                MenuRow {
                    width: ctxCol.width - 12
                    glyph: "\uE72C"
                    text: "刷新"
                    shortcut: "F5"
                    onClicked: browser.contextReload()
                }
                MenuRow {
                    width: ctxCol.width - 12
                    glyph: "\uE749"
                    text: "打印…"
                    shortcut: "Ctrl+P"
                    onClicked: browser.contextPrint()
                }
                MenuRow {
                    width: ctxCol.width - 12
                    glyph: "\uE943"
                    text: "查看网页源代码"
                    shortcut: "Ctrl+U"
                    onClicked: browser.contextViewSource()
                }
                MenuRow {
                    width: ctxCol.width - 12
                    glyph: "\uE7C5"
                    text: "检查"
                    shortcut: "F12"
                    itemEnabled: browser ? browser.devToolsEnabled : false
                    onClicked: browser.inspectFromContextMenu()
                }
                Rectangle {
                    width: ctxCol.width - 12
                    height: 1
                    color: Expressive.outlineVariant
                }
                MenuRow {
                    width: ctxCol.width - 12
                    glyph: "\uE774"
                    text: "用 Edge 打开此页"
                    onClicked: browser.contextOpenInEdge()
                }
            }
            }
        }
    }

    // ---- bookmark dialog (separate window) ----
    Window {
        id: bookmarkDialog
        objectName: "bookmarkDialog"
        flags: Qt.Dialog | Qt.FramelessWindowHint | Qt.NoDropShadowWindowHint
        transientParent: win
        color: "transparent"
        width: 420
        height: dlgCol.implicitHeight + 40
        visible: browser ? browser.bookmarkDialogVisible : false
        x: win.x + Math.round((win.width - width) / 2)
        y: win.y + Math.round((win.height - height) / 2) - 40
        property int selectedFolder: 0

        onVisibleChanged: {
            if (visible) {
                titleInput.text = browser.bookmarkDialogTitle
                urlInput.text = browser.bookmarkDialogUrl
                selectedFolder = browser.bookmarkDialogFolderId
                newFolderInput.text = ""
                bookmarkPop.start()
                requestActivate()
                titleInput.forceActiveFocus()
                titleInput.selectAll()
            }
        }
        PopFade {
            id: bookmarkPop
            target: bookmarkCard
            reduced: win.reduced
            duration: 160
        }
        Shortcut { sequence: "Esc"; onActivated: browser.closeBookmarkDialog() }

        Rectangle {
            id: bookmarkCard
            anchors.fill: parent
            radius: Expressive.shapeXl
            color: Expressive.surfaceContainer
            border.width: 1
            border.color: Expressive.glassBorder

            Column {
                id: dlgCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 20
                spacing: 10

                Text {
                    text: browser && browser.bookmarkDialogEditId > 0 ? "编辑收藏" : "添加收藏"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: 16
                    font.weight: Font.Medium
                }
                Text {
                    text: "名称"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                }
                Rectangle {
                    width: parent.width
                    height: 40
                    radius: Expressive.shapeLg
                    color: Expressive.surfaceContainerHigh
                    border.width: titleInput.activeFocus ? 2 : 1
                    border.color: titleInput.activeFocus ? Expressive.primary : Expressive.outlineVariant
                    TextInput {
                        id: titleInput
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        verticalAlignment: TextInput.AlignVCenter
                        color: Expressive.content
                        selectionColor: Expressive.primaryContainer
                        selectedTextColor: Expressive.contentPrimaryContainer
                        font.family: Expressive.fontFamily
                        font.pixelSize: 14
                        clip: true
                        Keys.onEscapePressed: browser.closeBookmarkDialog()
                    }
                }
                Text {
                    text: "网址"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                }
                Rectangle {
                    width: parent.width
                    height: 40
                    radius: Expressive.shapeLg
                    color: Expressive.surfaceContainerHigh
                    border.width: urlInput.activeFocus ? 2 : 1
                    border.color: urlInput.activeFocus ? Expressive.primary : Expressive.outlineVariant
                    TextInput {
                        id: urlInput
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        verticalAlignment: TextInput.AlignVCenter
                        color: Expressive.content
                        selectionColor: Expressive.primaryContainer
                        selectedTextColor: Expressive.contentPrimaryContainer
                        font.family: Expressive.fontFamily
                        font.pixelSize: 14
                        clip: true
                        Keys.onEscapePressed: browser.closeBookmarkDialog()
                    }
                }
                Text {
                    text: "保存到"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                }
                Rectangle {
                    width: parent.width
                    height: Math.min(160, folderCol.implicitHeight + 8)
                    radius: Expressive.shapeLg
                    color: Expressive.surfaceContainerLow
                    border.width: 1
                    border.color: Expressive.outlineVariant
                    clip: true

                    Flickable {
                        anchors.fill: parent
                        anchors.margins: 4
                        contentWidth: width
                        contentHeight: folderCol.implicitHeight
                        clip: true

                        Column {
                            id: folderCol
                            width: parent.width
                            spacing: 0

                            FolderRow {
                                width: folderCol.width
                                name: "书签栏"
                                selected: bookmarkDialog.selectedFolder === 0
                                onClicked: bookmarkDialog.selectedFolder = 0
                            }
                            Repeater {
                                model: browser ? browser.folders : []
                                delegate: FolderRow {
                                    width: folderCol.width
                                    name: (modelData.depth > 0 ? "  ".repeat(modelData.depth) : "") + modelData.name
                                    indent: (modelData.depth || 0) * 6
                                    selected: bookmarkDialog.selectedFolder === modelData.id
                                    onClicked: bookmarkDialog.selectedFolder = modelData.id
                                }
                            }
                        }
                    }
                }
                Row {
                    width: parent.width
                    spacing: 8

                    Rectangle {
                        width: parent.width - newFolderBtn.width - 8
                        height: 36
                        radius: Expressive.shapeLg
                        color: Expressive.surfaceContainerHigh
                        border.width: 1
                        border.color: newFolderInput.activeFocus ? Expressive.primary : Expressive.outlineVariant
                        TextInput {
                            id: newFolderInput
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 12
                            verticalAlignment: TextInput.AlignVCenter
                            color: Expressive.content
                            selectionColor: Expressive.primaryContainer
                            selectedTextColor: Expressive.contentPrimaryContainer
                            font.family: Expressive.fontFamily
                            font.pixelSize: 13
                            clip: true
                            onAccepted: newFolderBtn.create()
                            Keys.onEscapePressed: browser.closeBookmarkDialog()
                        }
                    }
                    Rectangle {
                        id: newFolderBtn
                        width: 76
                        height: 36
                        radius: Expressive.shapeLg
                        color: newFolderMouse.containsMouse ? Expressive.surfaceContainerHighest : Expressive.surfaceContainerHigh

                        function create() {
                            var name = newFolderInput.text.trim()
                            if (name.length === 0)
                                return
                            // New folders nest under the currently selected folder
                            // (root when "书签栏" is selected), forming a tree.
                            var parentId = bookmarkDialog.selectedFolder > 0
                                ? bookmarkDialog.selectedFolder : 0
                            var id = browser.createFolder(name, parentId)
                            if (id > 0) {
                                bookmarkDialog.selectedFolder = id
                                newFolderInput.text = ""
                            }
                        }

                        Text {
                            anchors.centerIn: parent
                            text: "新建文件夹"
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: 12
                            font.weight: Font.Medium
                        }
                        MouseArea {
                            id: newFolderMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: newFolderBtn.create()
                        }
                    }
                }
                Item {
                    width: parent.width
                    height: 36

                    Rectangle {
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        visible: browser && browser.bookmarkDialogEditId > 0
                        width: 72
                        height: 36
                        radius: Expressive.shapeLg
                        color: removeMouse.containsMouse ? Expressive.error : "transparent"
                        Text {
                            anchors.centerIn: parent
                            text: "移除"
                            color: removeMouse.containsMouse ? Expressive.contentError : Expressive.error
                            font.family: Expressive.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Medium
                        }
                        MouseArea {
                            id: removeMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: browser.deleteBookmark(browser.bookmarkDialogEditId)
                        }
                    }
                    Rectangle {
                        id: cancelBtn
                        anchors.right: saveBtn.left
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        width: 72
                        height: 36
                        radius: Expressive.shapeLg
                        color: cancelMouse.containsMouse ? Expressive.hover : "transparent"
                        Text {
                            anchors.centerIn: parent
                            text: "取消"
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: 13
                        }
                        MouseArea {
                            id: cancelMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: browser.closeBookmarkDialog()
                        }
                    }
                    Rectangle {
                        id: saveBtn
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        width: 84
                        height: 36
                        radius: Expressive.shapeLg
                        color: Expressive.primaryContainer
                        Text {
                            anchors.centerIn: parent
                            text: "保存"
                            color: Expressive.contentPrimaryContainer
                            font.family: Expressive.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Medium
                        }
                        MouseArea {
                            id: saveMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: browser.saveBookmark(titleInput.text, urlInput.text, bookmarkDialog.selectedFolder)
                        }
                    }
                }
            }
        }
    }

    // ---- permission dialog (separate window, 420 wide) ----
    Window {
        id: permissionDialog
        objectName: "permissionDialog"
        flags: Qt.Dialog | Qt.FramelessWindowHint | Qt.NoDropShadowWindowHint
        transientParent: win
        color: "transparent"
        width: 420
        height: permCol.implicitHeight + 48
        visible: browser ? browser.permissionVisible : false
        x: win.x + Math.round((win.width - width) / 2)
        y: win.y + Math.round((win.height - height) / 2) - 20

        onVisibleChanged: {
            if (visible) {
                permPop.start()
                requestActivate()
                permOnceBtn.forceActiveFocus()
            }
        }
        PopFade {
            id: permPop
            target: permCard
            reduced: win.reduced
            duration: 160
        }
        Shortcut { sequence: "Esc"; onActivated: browser.respondPermission(0) }

        Rectangle {
            id: permCard
            anchors.fill: parent
            radius: Expressive.shapeXl
            color: Expressive.surfaceContainer
            border.width: 1
            border.color: Expressive.glassBorder

            Column {
                id: permCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 24
                spacing: 12

                Text {
                    text: "允许 " + (browser ? browser.permissionOrigin : "") + " 使用"
                          + (browser ? browser.permissionKindName : "") + "？"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: 16
                    font.weight: Font.Medium
                    wrapMode: Text.Wrap
                    width: parent.width
                }
                Rectangle {
                    width: originPermText.implicitWidth + 20
                    height: 26
                    radius: Expressive.shapeSm
                    color: Expressive.surfaceContainerHigh
                    Text {
                        id: originPermText
                        anchors.centerIn: parent
                        text: browser ? browser.permissionOrigin : ""
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: 12
                    }
                }
                Text {
                    text: browser ? browser.permissionDescription : ""
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 14
                    wrapMode: Text.Wrap
                    width: parent.width
                }
                Row {
                    width: parent.width
                    spacing: 8
                    layoutDirection: Qt.RightToLeft

                    DialogBtn {
                        text: "始终允许"
                        primary: true
                        onClicked: browser.respondPermission(2)
                    }
                    DialogBtn {
                        id: permOnceBtn
                        text: "仅此一次"
                        onClicked: browser.respondPermission(1)
                    }
                    DialogBtn {
                        text: "阻止"
                        onClicked: browser.respondPermission(0)
                    }
                }
            }
        }
    }

    // ---- external protocol dialog ----
    Window {
        id: externalDialog
        objectName: "externalDialog"
        flags: Qt.Dialog | Qt.FramelessWindowHint | Qt.NoDropShadowWindowHint
        transientParent: win
        color: "transparent"
        width: 420
        height: extCol.implicitHeight + 48
        visible: browser ? browser.externalDialogVisible : false
        x: win.x + Math.round((win.width - width) / 2)
        y: win.y + Math.round((win.height - height) / 2) - 20
        property bool remember: false

        onVisibleChanged: {
            if (visible) {
                remember = false
                extPop.start()
                requestActivate()
            }
        }
        PopFade {
            id: extPop
            target: extCard
            reduced: win.reduced
            duration: 160
        }
        Shortcut { sequence: "Esc"; onActivated: browser.respondExternal(false, false) }

        Rectangle {
            id: extCard
            anchors.fill: parent
            radius: Expressive.shapeXl
            color: Expressive.surfaceContainer
            border.width: 1
            border.color: Expressive.glassBorder

            Column {
                id: extCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 24
                spacing: 12

                Text {
                    text: "在外部应用中打开" + (browser ? browser.externalSchemeName : "") + "链接？"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: 16
                    font.weight: Font.Medium
                    wrapMode: Text.Wrap
                    width: parent.width
                }
                Rectangle {
                    width: parent.width
                    height: 30
                    radius: Expressive.shapeSm
                    color: Expressive.surfaceContainerHigh
                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 10
                        anchors.right: parent.right
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        text: browser ? browser.externalUrl : ""
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: 12
                        elide: Text.ElideMiddle
                    }
                }
                Text {
                    text: "将交给系统上对应的应用处理：" + (browser ? browser.externalScheme : "")
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                    width: parent.width
                }
                Rectangle {
                    width: rememberText.implicitWidth + 40
                    height: 30
                    radius: Expressive.shapeSm
                    color: "transparent"
                    Text {
                        id: rememberText
                        anchors.left: parent.left
                        anchors.leftMargin: 2
                        anchors.verticalCenter: parent.verticalCenter
                        text: (externalDialog.remember ? "\uE73E" : "\uE739") + " 记住选择"
                        color: externalDialog.remember ? Expressive.primary : Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: 13
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: externalDialog.remember = !externalDialog.remember
                    }
                }
                Row {
                    width: parent.width
                    spacing: 8
                    layoutDirection: Qt.RightToLeft

                    DialogBtn {
                        text: "打开"
                        primary: true
                        onClicked: browser.respondExternal(true, externalDialog.remember)
                    }
                    DialogBtn {
                        text: "取消"
                        onClicked: browser.respondExternal(false, externalDialog.remember)
                    }
                }
            }
        }
    }

    // ---- tab title tooltip (below the strip, non-focusable) ----
    Window {
        id: tabTipWindow
        objectName: "tabTipWindow"
        flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
               | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
               | Qt.NoDropShadowWindowHint
        transientParent: win
        color: "transparent"
        visible: false
        x: -10000
        y: -10000
        width: 48
        height: 32
        onVisibleChanged: if (visible) tabTipPop.start()

        TextMetrics {
            id: tabTipMetrics
            font.family: Expressive.fontFamily
            font.pixelSize: 13
            text: tabStrip.tipText
        }

        NumberAnimation {
            id: tabTipPop
            target: tabTipCard
            property: "opacity"
            from: 0
            to: 1
            duration: win.reduced ? 1 : 120
            easing.type: Easing.OutCubic
        }

        Rectangle {
            id: tabTipCard
            anchors.fill: parent
            radius: Expressive.shapeSm
            color: Expressive.surfaceContainerHigh
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.content, 0.14)

            Text {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                verticalAlignment: Text.AlignVCenter
                text: tabStrip.tipText
                elide: Text.ElideRight
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 13
            }
        }
    }

    // ---- status toast (separate tool window, non-focusable) ----
    Window {
        id: statusToast
        objectName: "statusToast"
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowTransparentForInput | Qt.NoDropShadowWindowHint
               | Qt.WindowDoesNotAcceptFocus | Qt.WindowStaysOnTopHint
        transientParent: win
        color: "transparent"
        width: 360
        height: 48
        visible: browser ? browser.statusText.length > 0 : false
        x: win.x + win.width - width - 16
        y: win.y + win.height - height - 16
        onVisibleChanged: if (visible) statusPop.start()
        NumberAnimation {
            id: statusPop
            target: statusCard
            property: "opacity"
            from: 0
            to: 1
            duration: win.reduced ? 1 : 160
            easing.type: Easing.OutCubic
        }

        Rectangle {
            id: statusCard
            anchors.fill: parent
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainerHigh
            border.width: 1
            border.color: Expressive.glassBorder
            Text {
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                text: browser ? browser.statusText : ""
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 13
                elide: Text.ElideMiddle
            }
        }
    }

    // ---- download toast (separate tool window, non-focusable, auto-hide in C++) ----
    Window {
        id: toastWindow
        objectName: "toastWindow"
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus | Qt.WindowStaysOnTopHint | Qt.NoDropShadowWindowHint
        transientParent: win
        color: "transparent"
        width: 420
        height: 64
        visible: browser ? browser.toastVisible : false
        x: win.x + win.width - width - 16
        y: win.y + win.height - height - 16
        onVisibleChanged: if (visible) toastPop.start()
        PopFade {
            id: toastPop
            target: toastCard
            reduced: win.reduced
            duration: 160
            fromScale: 0.96
        }

        Rectangle {
            id: toastCard
            anchors.fill: parent
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainerHigh
            border.width: 1
            border.color: Expressive.glassBorder

            // Hover anywhere on the toast (including its action/close buttons)
            // pauses the auto-hide timer; child MouseAreas must not break it.
            HoverHandler {
                onHoveredChanged: browser.setToastHover(hovered)
            }

            MouseArea {
                anchors.fill: parent
                onClicked: browser.toastOpenDownloads()
            }

            Row {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 8
                spacing: 10

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: browser && browser.toastFailed ? "\uE783" : "\uE896"
                    color: browser && browser.toastFailed ? Expressive.error : Expressive.primary
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 18
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(40, parent.width - 46 - actionBtn.width - closeBtn.width - 20)
                    spacing: 2
                    Text {
                        width: parent.width
                        text: browser ? browser.toastTitle : ""
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 14
                        elide: Text.ElideRight
                    }
                    Text {
                        width: parent.width
                        text: browser ? browser.toastSubtitle : ""
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: 12
                        elide: Text.ElideMiddle
                    }
                }
                Rectangle {
                    id: actionBtn
                    anchors.verticalCenter: parent.verticalCenter
                    visible: browser && browser.toastActionText.length > 0
                    width: visible ? actionLabel.implicitWidth + 20 : 0
                    height: 32
                    radius: Expressive.shapeLg
                    color: actionMouse.containsMouse ? Expressive.surfaceContainerHighest
                                                     : Expressive.surfaceContainerHigh
                    Text {
                        id: actionLabel
                        anchors.centerIn: parent
                        text: browser ? browser.toastActionText : ""
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }
                    MouseArea {
                        id: actionMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: browser.toastAction()
                    }
                }
                Rectangle {
                    id: closeBtn
                    anchors.verticalCenter: parent.verticalCenter
                    width: 26
                    height: 26
                    radius: Expressive.shapeFull
                    color: closeMouse.containsMouse ? Expressive.hover : "transparent"
                    Text {
                        anchors.centerIn: parent
                        text: "\uE8BB"
                        color: Expressive.contentVariant
                        font.family: "Segoe MDL2 Assets"
                        font.pixelSize: 10
                    }
                    MouseArea {
                        id: closeMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: browser.dismissToast()
                    }
                }
            }
        }
    }

    // ---- floating transfer panel (Tender-style download queue) ----
    Window {
        id: transferPanel
        objectName: "transferPanel"
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus | Qt.WindowStaysOnTopHint | Qt.NoDropShadowWindowHint
        transientParent: win
        color: "transparent"
        width: 460
        height: Math.min(440, 64 + Math.max(1, transferList.count) * 68)
        visible: browser ? browser.transferPanelVisible : false
        x: win.x + win.width - width - 16
        y: win.y + win.height - height - ((browser && browser.toastVisible) ? 88 : 16)
        onVisibleChanged: if (visible) transferPop.start()
        PopFade {
            id: transferPop
            target: transferCard
            reduced: win.reduced
            duration: 160
            fromScale: 0.96
        }
        function formatBytes(n) {
            if (!n || n <= 0)
                return "0 B"
            var units = ["B", "KB", "MB", "GB", "TB"]
            var i = 0
            var v = n
            while (v >= 1024 && i < units.length - 1) {
                v /= 1024
                ++i
            }
            var text = i === 0 ? String(Math.round(v)) : v.toFixed(v >= 100 ? 0 : (v >= 10 ? 1 : 2))
            return text + " " + units[i]
        }
        function stateLine(item) {
            var total = item.total || 0
            var recv = item.received || 0
            if (item.state === "done")
                return "已完成 · " + formatBytes(recv)
            if (item.state === "failed")
                return "失败" + (item.error && item.error.length > 0 ? " · " + item.error : "")
            if (item.state === "canceled")
                return "已取消"
            if (item.state === "paused")
                return "已暂停 · " + formatBytes(recv)
            if (item.state === "queued")
                return "排队中" + (item.queueIndex >= 0 ? " · 第 " + (item.queueIndex + 1) + " 位" : "")
            var line = "下载中 · " + formatBytes(recv)
                + (total > 0 ? " / " + formatBytes(total) : "")
            if (item.speed > 0)
                line += " · " + formatBytes(item.speed) + "/s"
            if (item.streams > 0)
                line += " · " + item.streams + " 流"
            return line
        }

        Rectangle {
            id: transferCard
            anchors.fill: parent
            radius: Expressive.shapeXl
            color: Expressive.surfaceContainer
            border.width: 1
            border.color: Expressive.glassBorder

            Item {
                id: transferHeader
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 52

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 18
                    anchors.verticalCenter: parent.verticalCenter
                    text: "传输"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                }
                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 64
                    anchors.verticalCenter: parent.verticalCenter
                    text: browser && browser.activeDownloadCount > 0
                        ? browser.activeDownloadCount + " 个任务进行中" : "空闲"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                }
                Row {
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4

                    Rectangle {
                        width: downloadPageLabel.implicitWidth + 20
                        height: 30
                        radius: Expressive.shapeFull
                        color: dlPageMouse.containsMouse ? Expressive.surfaceContainerHighest
                                                         : Expressive.surfaceContainerHigh
                        Text {
                            id: downloadPageLabel
                            anchors.centerIn: parent
                            text: "全部下载"
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: 12
                        }
                        MouseArea {
                            id: dlPageMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: {
                                browser.hideTransferPanel()
                                browser.openInternal("downloads")
                            }
                        }
                    }
                    Rectangle {
                        width: 28
                        height: 28
                        radius: Expressive.shapeFull
                        color: tCloseMouse.containsMouse ? Expressive.hover : "transparent"
                        Text {
                            anchors.centerIn: parent
                            text: "\uE8BB"
                            color: Expressive.contentVariant
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 10
                        }
                        MouseArea {
                            id: tCloseMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: browser.hideTransferPanel()
                        }
                    }
                }
            }

            ListView {
                id: transferList
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: transferHeader.bottom
                anchors.bottom: parent.bottom
                anchors.margins: 10
                anchors.topMargin: 2
                clip: true
                spacing: 6
                model: browser ? browser.downloads : []

                delegate: Rectangle {
                    width: transferList.width
                    height: 62
                    radius: Expressive.shapeLgInc
                    color: Expressive.surfaceContainerLow
                    border.width: 1
                    border.color: transferDrag.dragging ? Expressive.primary : Expressive.outlineVariant

                    DownloadDragArea {
                        id: transferDrag
                        anchors.fill: parent
                        downloadKey: modelData.key
                        downloadState: modelData.state
                    }

                    Column {
                        anchors.left: parent.left
                        anchors.leftMargin: 12
                        anchors.right: rowActions.left
                        anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4

                        Text {
                            width: parent.width
                            text: modelData.name && modelData.name.length > 0 ? modelData.name : "下载文件"
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Medium
                            elide: Text.ElideMiddle
                        }
                        Text {
                            width: parent.width
                            text: transferPanel.stateLine(modelData)
                            color: modelData.state === "failed" ? Expressive.error : Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }
                        Rectangle {
                            visible: modelData.state === "active" || modelData.state === "queued"
                                || modelData.state === "paused"
                            width: parent.width
                            height: 3
                            radius: Expressive.shapeFull
                            color: Expressive.surfaceContainerHighest
                            Rectangle {
                                height: parent.height
                                radius: parent.radius
                                width: {
                                    var total = modelData.total || 0
                                    var recv = modelData.received || 0
                                    if (total <= 0)
                                        return modelData.state === "active" ? parent.width * 0.3 : 0
                                    return parent.width * Math.max(0, Math.min(1, recv / total))
                                }
                                color: modelData.state === "paused" ? Expressive.outline : Expressive.primary
                            }
                        }
                    }

                    Row {
                        id: rowActions
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2

                        // Queue ordering (only for waiting jobs): up / down / pin.
                        Row {
                            visible: modelData.state === "queued"
                            spacing: 2
                            PanelIconBtn {
                                glyph: "\uE74A"
                                tip: "上移"
                                btnEnabled: modelData.canMoveUp === true
                                onClicked: browser.moveDownload(modelData.key, -1)
                            }
                            PanelIconBtn {
                                glyph: "\uE74B"
                                tip: "下移"
                                btnEnabled: modelData.canMoveDown === true
                                onClicked: browser.moveDownload(modelData.key, 1)
                            }
                            PanelIconBtn {
                                glyph: "\uE718"
                                tip: "置顶"
                                btnEnabled: modelData.canPin === true
                                onClicked: browser.pinDownload(modelData.key)
                            }
                        }
                        PanelIconBtn {
                            visible: modelData.state === "active" || modelData.state === "queued"
                            glyph: "\uE769"
                            tip: "暂停"
                            onClicked: browser.pauseDownload(modelData.key)
                        }
                        PanelIconBtn {
                            visible: modelData.state === "paused"
                            glyph: "\uE768"
                            tip: "继续"
                            onClicked: browser.resumeDownload(modelData.key)
                        }
                        PanelIconBtn {
                            visible: modelData.state === "failed" || modelData.state === "canceled"
                            glyph: "\uE72C"
                            tip: "重试"
                            onClicked: browser.retryDownload(modelData.key)
                        }
                        PanelIconBtn {
                            visible: modelData.state === "active" || modelData.state === "queued"
                                || modelData.state === "paused" || modelData.state === "failed"
                                || modelData.state === "canceled"
                            glyph: "\uE711"
                            tip: "取消"
                            onClicked: browser.cancelDownload(modelData.key)
                        }
                        PanelIconBtn {
                            visible: modelData.state === "done"
                            glyph: "\uE838"
                            tip: "打开所在文件夹"
                            onClicked: browser.openDownloadFolder(modelData.path || modelData.key)
                        }
                        PanelIconBtn {
                            visible: modelData.state !== "active" && modelData.state !== "queued"
                            glyph: "\uE74D"
                            tip: "移除记录"
                            onClicked: browser.removeDownloadRecord(modelData.key)
                        }
                    }
                }
            }

            Text {
                visible: transferList.count === 0
                anchors.centerIn: parent
                anchors.verticalCenterOffset: 20
                text: "没有传输任务"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 13
            }
        }
    }

    component PanelIconBtn: Rectangle {
        property string glyph: ""
        property string tip: ""
        property bool btnEnabled: true
        signal clicked()
        width: 26
        height: 28
        radius: Expressive.shapeFull
        color: pibMouse.containsMouse && btnEnabled ? Expressive.hover : "transparent"
        opacity: btnEnabled ? 1.0 : 0.32
        Text {
            anchors.centerIn: parent
            text: parent.glyph
            color: Expressive.contentVariant
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 11
        }
        MouseArea {
            id: pibMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: parent.btnEnabled
            onClicked: parent.clicked()
        }
    }

    // ---- close confirmation (separate dialog window) ----
    Window {
        id: closeConfirmDialog
        objectName: "closeConfirmDialog"
        flags: Qt.Dialog | Qt.FramelessWindowHint | Qt.NoDropShadowWindowHint
        transientParent: win
        color: "transparent"
        width: 420
        height: closeCol.implicitHeight + 40
        visible: browser ? browser.closeConfirmVisible : false
        x: win.x + Math.round((win.width - width) / 2)
        y: win.y + Math.round((win.height - height) / 2) - 40
        onVisibleChanged: if (visible) closePop.start()
        PopFade {
            id: closePop
            target: closeCard
            reduced: win.reduced
            duration: 160
        }
        Shortcut { sequence: "Esc"; onActivated: browser.respondCloseConfirm(false) }

        Rectangle {
            id: closeCard
            anchors.fill: parent
            radius: Expressive.shapeXl
            color: Expressive.surfaceContainer
            border.width: 1
            border.color: Expressive.glassBorder

            Column {
                id: closeCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 20
                spacing: 12
                Text {
                    text: "有下载正在进行"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: 18
                    font.weight: Font.Medium
                }
                Text {
                    width: parent.width
                    text: "关闭窗口会暂停进行中的下载并保留 .part，下次可继续。仍要关闭吗？"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 13
                    wrapMode: Text.WordWrap
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    DialogBtn {
                        text: "取消"
                        onClicked: browser.respondCloseConfirm(false)
                    }
                    DialogBtn {
                        text: "仍要关闭"
                        primary: true
                        onClicked: browser.respondCloseConfirm(true)
                    }
                }
            }
        }
    }

    // ---- Tender-style "另存到" folder picker (image links) ----
    SaveFileDialog {
        id: saveFileDialog
        parentWindow: win
    }

    // ---- shortcuts (chrome/QML focus; page focus is handled by the engine) ----
    Shortcut { sequence: "Ctrl+T"; onActivated: browser.newTab("") }
    Shortcut { sequence: "Ctrl+N"; onActivated: browser.newWindow("") }
    Shortcut { sequence: "Ctrl+W"; onActivated: browser.closeTab(browser.activeTabIndex) }
    Shortcut { sequence: "Ctrl+F"; onActivated: browser.openFind() }
    Shortcut { sequence: "Ctrl+G"; onActivated: browser.findNext() }
    Shortcut { sequence: "Ctrl+Shift+G"; onActivated: browser.findPrev() }
    Shortcut { sequence: "F3"; onActivated: browser.findNext() }
    Shortcut { sequence: "Shift+F3"; onActivated: browser.findPrev() }
    Shortcut { sequence: "Ctrl+P"; onActivated: browser.printPage() }
    Shortcut { sequence: "Ctrl+U"; onActivated: browser.viewSource() }
    Shortcut { sequence: "Ctrl+Shift+T"; onActivated: browser.reopenClosedTab() }
    Shortcut { sequence: "Ctrl+Tab"; onActivated: browser.handleShortcutKey(Qt.Key_Tab, Qt.ControlModifier) }
    Shortcut { sequence: "Ctrl+Shift+Tab"; onActivated: browser.handleShortcutKey(Qt.Key_Backtab, Qt.ControlModifier | Qt.ShiftModifier) }
    Shortcut { sequence: "Ctrl+L"; onActivated: win.focusOmnibox() }
    Shortcut { sequence: "Alt+D"; onActivated: win.focusOmnibox() }
    Shortcut { sequence: "F5"; onActivated: browser.reload() }
    Shortcut { sequence: "Ctrl+R"; onActivated: browser.reload() }
    Shortcut { sequence: "F11"; onActivated: browser.toggleFullScreen() }
    Shortcut { sequence: "F12"; onActivated: browser.handleShortcutKey(Qt.Key_F12, 0) }
    Shortcut { sequence: "Ctrl+J"; onActivated: browser.openInternal("downloads") }
    Shortcut { sequence: "Ctrl+H"; onActivated: browser.openInternal("history") }
    // Page focus goes through the WebView2 accelerator handler; these cover
    // internal QML pages, where no WebView2 child has keyboard focus.
    Shortcut { sequence: "Alt+Left"; onActivated: browser.goBack() }
    Shortcut { sequence: "Alt+Right"; onActivated: browser.goForward() }
    Shortcut { sequence: "Ctrl+Shift+Delete"; onActivated: browser.handleShortcutKey(Qt.Key_Delete, Qt.ControlModifier | Qt.ShiftModifier) }
    Shortcut { sequence: "Ctrl+O"; onActivated: browser.openLocalFile() }
    Shortcut { sequence: "Ctrl+D"; onActivated: browser.openBookmarkDialog() }
    Shortcut { sequence: "Ctrl+0"; onActivated: browser.zoomReset() }
    Shortcut { sequence: "Ctrl+="; onActivated: browser.zoomIn() }
    Shortcut { sequence: "Ctrl+Plus"; onActivated: browser.zoomIn() }
    Shortcut { sequence: "Ctrl+-"; onActivated: browser.zoomOut() }
    Shortcut { sequence: "Esc"; onActivated: browser.handleShortcutKey(Qt.Key_Escape, 0) }

    Connections {
        target: browser
        function onUrlChanged() {
            if (!omniboxInput.activeFocus)
                omniboxInput.text = win.displayUrl(browser.url, false)
        }
        function onTabsChanged() {
            win.syncTabs()
        }
        function onChromeDismissRequested() {
            win.blurChromeInputs()
        }
        function onFocusOmniboxRequested() {
            win.focusOmnibox()
        }
        function onOmniboxSuggestionsUpdated(query, rows) {
            omniboxPopup.applyRemote(query, rows)
        }
        function onFocusFindRequested() {
            findInput.forceActiveFocus()
            findInput.selectAll()
        }
        function onFindChanged() {
            if (browser.findVisible && findInput.text.length === 0)
                findInput.text = browser.findQuery
        }
    }

    Component.onCompleted: {
        win.syncTabs()
        win.reportGeometry()
        omniboxInput.focus = false
    }

    component FindNavButton: Rectangle {
        property string glyph: ""
        signal clicked()
        width: 32
        height: 32
        radius: Expressive.shapeMd
        color: findNavMouse.containsMouse ? Expressive.hover : "transparent"
        Text {
            anchors.centerIn: parent
            text: parent.glyph
            color: Expressive.content
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 12
        }
        MouseArea {
            id: findNavMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: parent.clicked()
        }
    }

    component DialogBtn: Rectangle {
        property string text: ""
        property bool primary: false
        signal clicked()
        width: btnText.implicitWidth + 32
        height: 36
        radius: Expressive.shapeLg
        color: primary
            ? (btnMouse.containsMouse ? Expressive.primary : Expressive.primaryContainer)
            : (btnMouse.containsMouse ? Expressive.hover : "transparent")
        border.width: primary ? 0 : 1
        border.color: Expressive.outlineVariant
        Text {
            id: btnText
            anchors.centerIn: parent
            text: parent.text
            color: parent.primary
                ? (btnMouse.containsMouse ? Expressive.contentPrimary : Expressive.contentPrimaryContainer)
                : Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 13
            font.weight: parent.primary ? Font.Medium : Font.Normal
        }
        MouseArea {
            id: btnMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: parent.clicked()
        }
    }

    component NavButton: Rectangle {
        property string glyph: ""
        property int glyphSize: 16
        property bool active: true
        property string tooltip: ""
        property int badge: 0
        signal clicked()
        width: 34
        height: 34
        radius: Expressive.shapeFull
        color: navMouse.containsMouse && active ? Expressive.hover : "transparent"
        opacity: active ? 1.0 : 0.38

        Text {
            anchors.centerIn: parent
            text: parent.glyph
            color: Expressive.content
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: parent.glyphSize
        }
        Rectangle {
            visible: parent.badge > 0
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.rightMargin: 2
            anchors.topMargin: 2
            width: badgeText.implicitWidth + 10
            height: 16
            radius: Expressive.shapeFull
            color: Expressive.primary
            Text {
                id: badgeText
                anchors.centerIn: parent
                text: parent.parent.badge > 99 ? "99+" : String(parent.parent.badge)
                color: Expressive.contentPrimary
                font.family: Expressive.fontFamily
                font.pixelSize: 10
                font.weight: Font.DemiBold
            }
        }
        MouseArea {
            id: navMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: parent.active
            onPressed: win.blurChromeInputs()
            onClicked: parent.clicked()
        }
    }

    component WinButton: Rectangle {
        property string glyph: ""
        property bool close: false
        signal clicked()
        width: 32
        height: 28
        radius: Expressive.shapeFull
        color: winMouse.containsMouse ? (close ? Expressive.error : Expressive.hover) : "transparent"

        Text {
            anchors.centerIn: parent
            text: parent.glyph
            color: winMouse.containsMouse && parent.close ? Expressive.contentError : Expressive.content
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 12
        }
        MouseArea {
            id: winMouse
            anchors.fill: parent
            hoverEnabled: true
            onPressed: win.blurChromeInputs()
            onClicked: parent.clicked()
        }
    }

    component MenuRow: Rectangle {
        property string glyph: ""
        property string text: ""
        property string shortcut: ""
        property bool itemEnabled: true
        property bool selected: false
        readonly property bool isMenuItem: true
        signal clicked()
        height: 34
        radius: Expressive.shapeMd
        color: selected ? Expressive.primaryContainer
                        : (rowMouse.containsMouse && itemEnabled ? Expressive.hover : "transparent")
        opacity: itemEnabled ? 1.0 : 0.38

        Text {
            visible: parent.glyph.length > 0
            anchors.left: parent.left
            anchors.leftMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            text: parent.glyph
            color: Expressive.contentVariant
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 14
        }
        Text {
            anchors.left: parent.left
            anchors.leftMargin: parent.glyph.length > 0 ? 36 : 12
            anchors.right: shortcutText.left
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            text: parent.text
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 14
            elide: Text.ElideRight
        }
        Text {
            id: shortcutText
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            text: parent.shortcut
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 12
        }
        MouseArea {
            id: rowMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: parent.itemEnabled
            onClicked: parent.clicked()
        }
    }

    component MenuIconButton: Rectangle {
        property string glyph: ""
        signal clicked()
        width: 32
        height: 32
        radius: Expressive.shapeFull
        color: iconMouse.containsMouse ? Expressive.hover : "transparent"
        Text {
            anchors.centerIn: parent
            text: parent.glyph
            color: Expressive.content
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 13
        }
        MouseArea {
            id: iconMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: parent.clicked()
        }
    }

    component FolderRow: Rectangle {
        property string name: ""
        property int indent: 0
        property bool selected: false
        signal clicked()
        height: 32
        radius: Expressive.shapeSm
        color: rowMouse.containsMouse ? Expressive.hover : (selected ? Expressive.primaryContainer : "transparent")
        Text {
            anchors.left: parent.left
            anchors.leftMargin: 10 + parent.indent
            anchors.right: checkMark.left
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            text: parent.name
            elide: Text.ElideRight
            color: parent.selected ? Expressive.contentPrimaryContainer : Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 13
        }
        Text {
            id: checkMark
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            visible: parent.selected
            text: "\uE73E"
            color: Expressive.contentPrimaryContainer
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 12
        }
        MouseArea {
            id: rowMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: parent.clicked()
        }
    }
}
