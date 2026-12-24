import QtQuick
import QtQuick.Window
import TenderBrowser

Window {
    id: win
    objectName: "browserWindow"
    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    width: 1280
    height: 820
    minimumWidth: 760
    minimumHeight: 480
    visible: true
    title: (browser && browser.title.length > 0 ? browser.title + " — " : "") + "TenderBrowser"

    readonly property bool isMaximized: win.visibility === Window.Maximized
    readonly property int tabStripHeight: 44
    readonly property int toolbarHeight: 52
    readonly property int chromeHeight: tabStripHeight + toolbarHeight

    function displayUrl(u) {
        if (!u || u === "about:blank")
            return ""
        return u
    }

    function reportGeometry() {
        if (!contentArea || !browser)
            return
        var p = contentArea.mapToItem(null, 0, 0)
        browser.updateContentGeometry(p.x, p.y, contentArea.width, contentArea.height)
    }

    // NOTE: Qt Quick's swapchain composites over the WebView2 child HWND, so
    // QML must only paint the chrome (and nothing in the content rect); the
    // content region stays transparent for the engine to show through.

    Item {
        id: chrome
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: win.chromeHeight

        Rectangle {
            anchors.fill: parent
            radius: win.isMaximized ? 0 : Expressive.shapeXl
            color: Expressive.surfaceContainer
        }
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: win.isMaximized ? parent.height : Math.max(0, parent.height - Expressive.shapeXl)
            color: Expressive.surfaceContainer
        }
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 1
            color: Expressive.outlineVariant
        }

        // ---- tab strip (44) ----
        Item {
            id: tabStrip
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: win.tabStripHeight

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                onPressed: (mouse) => {
                    if (mouse.button === Qt.LeftButton)
                        win.startSystemMove()
                }
                onDoubleClicked: {
                    if (win.isMaximized)
                        win.showNormal()
                    else
                        win.showMaximized()
                }
            }

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                text: browser && browser.title.length > 0 ? browser.title : "TenderBrowser"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 13
                font.weight: Font.Medium
                elide: Text.ElideRight
                width: Math.min(implicitWidth, parent.width - 160)
            }

            Row {
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2

                WinButton {
                    glyph: "\uE921"
                    onClicked: win.showMinimized()
                }
                WinButton {
                    glyph: win.isMaximized ? "\uE923" : "\uE922"
                    onClicked: {
                        if (win.isMaximized)
                            win.showNormal()
                        else
                            win.showMaximized()
                    }
                }
                WinButton {
                    glyph: "\uE8BB"
                    close: true
                    onClicked: win.close()
                }
            }
        }

        // ---- toolbar (52) ----
        Item {
            id: toolbar
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: tabStrip.bottom
            height: win.toolbarHeight

            Row {
                id: navLeft
                anchors.left: parent.left
                anchors.leftMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4

                NavButton {
                    glyph: "\uE72B"
                    active: browser ? browser.canGoBack : false
                    onClicked: browser.goBack()
                }
                NavButton {
                    glyph: "\uE72A"
                    active: browser ? browser.canGoForward : false
                    onClicked: browser.goForward()
                }
                NavButton {
                    glyph: browser && browser.loading ? "\uE711" : "\uE72C"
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
                anchors.left: navLeft.right
                anchors.leftMargin: 8
                anchors.right: goButton.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                height: 40
                radius: Expressive.shapeLg
                color: Expressive.surfaceContainerHigh
                border.width: urlInput.activeFocus ? 2 : 1
                border.color: urlInput.activeFocus ? Expressive.primary : Expressive.outlineVariant

                TextInput {
                    id: urlInput
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    verticalAlignment: TextInput.AlignVCenter
                    color: Expressive.content
                    selectionColor: Expressive.primaryContainer
                    selectedTextColor: Expressive.contentPrimaryContainer
                    font.family: Expressive.fontFamily
                    font.pixelSize: 14
                    clip: true
                    text: win.displayUrl(browser ? browser.url : "")
                    onAccepted: browser.navigateRequested(text)
                    Keys.onPressed: (event) => {
                        if (event.key === Qt.Key_Escape) {
                            urlInput.text = win.displayUrl(browser.url)
                            urlInput.focus = false
                            contentArea.forceActiveFocus()
                            event.accepted = true
                        }
                    }
                }
            }

            NavButton {
                id: goButton
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                width: 56
                glyph: "Go"
                glyphSize: 14
                onClicked: browser.navigateRequested(urlInput.text)
            }
        }
    }

    // Content rect: WebView2 renders here as a native child HWND. Nothing in
    // QML may be layered on top of this item (airspace rule).
    Item {
        id: contentArea
        objectName: "contentArea"
        x: 0
        y: win.chromeHeight
        width: win.width
        height: win.height - win.chromeHeight

        onXChanged: win.reportGeometry()
        onYChanged: win.reportGeometry()
        onWidthChanged: win.reportGeometry()
        onHeightChanged: win.reportGeometry()
    }

    Connections {
        target: browser
        function onUrlChanged() {
            if (!urlInput.activeFocus)
                urlInput.text = win.displayUrl(browser.url)
        }
    }

    Component.onCompleted: {
        win.reportGeometry()
        urlInput.focus = false
    }

    component NavButton: Rectangle {
        property string glyph: ""
        property int glyphSize: 18
        property bool active: true
        signal clicked()
        width: 40
        height: 40
        radius: Expressive.shapeFull
        color: navMouse.containsMouse && active ? Expressive.hover : "transparent"
        opacity: active ? 1.0 : 0.38

        Text {
            anchors.centerIn: parent
            text: parent.glyph
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: parent.glyphSize
        }
        MouseArea {
            id: navMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: parent.active
            onClicked: parent.clicked()
        }
    }

    component WinButton: Rectangle {
        property string glyph: ""
        property bool close: false
        signal clicked()
        width: 36
        height: 32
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
            onClicked: parent.clicked()
        }
    }
}
