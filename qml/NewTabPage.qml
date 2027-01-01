import QtQuick
import Breezer

Item {
    id: page
    objectName: "newTabPage"
    anchors.fill: parent

    readonly property var sites: browser ? browser.topSites : []
    readonly property bool reduced: browser ? browser.reducedMotion : false

    // L3 search suggestions for the home search box (same provider as the
    // toolbar omnibox: local rows first, remote suggest rows appended).
    property var suggestRows: []
    property int suggestSelected: 0
    property bool suggestOpen: false
    property string suggestLastQuery: ""
    property string suggestLastInput: ""

    // Clicking/focusing the empty box opens the stored search history; typing
    // switches to the local + remote suggestion list. History rows carry a
    // per-row delete button on the right.
    function showHistory() {
        if (!browser)
            return
        suggestLastInput = ""
        suggestLastQuery = ""
        browser.requestOmniboxSuggestions("")
        var rows = browser.searchHistoryRows()
        suggestRows = rows ? rows : []
        suggestSelected = 0
        suggestOpen = suggestRows.length > 0 && newTabInput.activeFocus
    }
    function refreshSuggest(query) {
        if (!browser)
            return
        var raw = query || ""
        var trimmed = raw.trim()
        suggestLastInput = trimmed
        suggestLastQuery = trimmed.indexOf("?") === 0 ? trimmed.substring(1).trim() : trimmed
        if (trimmed.length === 0) {
            showHistory()
            return
        }
        suggestRows = browser.omniboxSuggestions(raw)
        suggestSelected = 0
        suggestOpen = suggestRows.length > 0 && newTabInput.activeFocus
        browser.requestOmniboxSuggestions(raw)
    }
    function closeSuggest() {
        suggestOpen = false
        suggestRows = []
        suggestSelected = 0
        if (browser)
            browser.requestOmniboxSuggestions("")
    }
    function applyRemote(query, remoteRows) {
        if (!remoteRows || remoteRows.length === 0)
            return
        if (query !== suggestLastQuery)
            return
        if ((newTabInput.text || "").trim() !== suggestLastInput)
            return
        var base = []
        var seen = {}
        for (var i = 0; i < suggestRows.length; ++i) {
            var r = suggestRows[i]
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
        suggestRows = base.concat(extra)
        if (suggestSelected >= suggestRows.length)
            suggestSelected = suggestRows.length - 1
    }
    function moveSuggest(delta) {
        if (suggestRows.length === 0)
            return
        suggestSelected = (suggestSelected + delta + suggestRows.length) % suggestRows.length
        suggestList.positionViewAtIndex(suggestSelected, ListView.Contain)
    }
    function currentSuggest() {
        return (suggestSelected >= 0 && suggestSelected < suggestRows.length)
            ? suggestRows[suggestSelected] : null
    }
    function activateSuggest() {
        var row = currentSuggest()
        if (!row)
            return
        var kind = row["kind"] || ""
        var url = row["url"] || ""
        var ti = row["tabIndex"]
        newTabInput.text = ""
        newTabInput.focus = false
        closeSuggest()
        browser.dismissChrome()
        browser.openSuggestion(kind, url, ti, false, row["title"] || "")
    }

    Rectangle {
        anchors.fill: parent
        color: Expressive.surface
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: {
            newTabInput.focus = false
            if (browser)
                browser.dismissChrome()
        }
    }

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: -Math.round(page.height * 0.07)
        width: Math.min(680, page.width - 128)
        spacing: 10

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Breezer"
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 64
            font.weight: Font.DemiBold
            font.letterSpacing: -0.8
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "输入网址或搜索"
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 14
        }
        Item { width: 1; height: 10 }

        Rectangle {
            id: searchBox
            z: 5
            width: parent.width
            height: 56
            radius: Expressive.shapeLgInc
            color: Expressive.surfaceContainerHigh
            border.width: newTabInput.activeFocus ? 2 : 1
            border.color: newTabInput.activeFocus ? Expressive.primary : Expressive.outlineVariant

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                text: "\uE721"
                color: Expressive.contentVariant
                font.family: "Segoe MDL2 Assets"
                font.pixelSize: 16
            }
            TextInput {
                id: newTabInput
                anchors.left: parent.left
                anchors.leftMargin: 46
                anchors.right: parent.right
                anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                verticalAlignment: TextInput.AlignVCenter
                color: Expressive.content
                selectionColor: Expressive.primaryContainer
                selectedTextColor: Expressive.contentPrimaryContainer
                font.family: Expressive.fontFamily
                font.pixelSize: 16
                clip: true
                onAccepted: {
                    if (page.suggestOpen && page.currentSuggest()) {
                        page.activateSuggest()
                        return
                    }
                    var t = text
                    text = ""
                    focus = false
                    page.closeSuggest()
                    browser.dismissChrome()
                    browser.navigateRequested(t)
                }
                onActiveFocusChanged: {
                    if (activeFocus) {
                        if (browser)
                            browser.warmUpActiveEngine()
                        if (text.trim().length > 0)
                            page.refreshSuggest(text)
                        else
                            page.showHistory()
                    } else if (page.suggestOpen || page.suggestRows.length > 0) {
                        page.closeSuggest()
                    }
                }
                onTextEdited: newTabDebounce.restart()
                Keys.onPressed: (event) => {
                    if (event.key === Qt.Key_Down) {
                        if (page.suggestOpen) {
                            page.moveSuggest(1)
                            event.accepted = true
                        }
                    } else if (event.key === Qt.Key_Up) {
                        if (page.suggestOpen) {
                            page.moveSuggest(-1)
                            event.accepted = true
                        }
                    } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                        if (page.suggestOpen && page.currentSuggest()) {
                            page.activateSuggest()
                            event.accepted = true
                        }
                    } else if (event.key === Qt.Key_Tab) {
                        var row = page.currentSuggest()
                        if (page.suggestOpen && row) {
                            newTabInput.text = row["url"] || newTabInput.text
                            newTabInput.selectAll()
                            page.refreshSuggest(newTabInput.text)
                            event.accepted = true
                        }
                    } else if (event.key === Qt.Key_Escape) {
                        if (page.suggestOpen) {
                            page.closeSuggest()
                        } else {
                            text = ""
                            focus = false
                        }
                        event.accepted = true
                    }
                }
            }
            Text {
                visible: newTabInput.text.length === 0 && !newTabInput.activeFocus
                anchors.left: newTabInput.left
                anchors.verticalCenter: parent.verticalCenter
                text: "搜索或输入网址"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 16
            }

            Rectangle {
                id: suggestPanel
                objectName: "newTabSuggestPanel"
                visible: page.suggestOpen
                z: 50
                x: 0
                y: searchBox.height + 8
                width: searchBox.width
                height: Math.min(suggestList.contentHeight, 320) + 8
                radius: Expressive.shapeLg
                color: Expressive.surfaceContainer
                border.width: 1
                border.color: Expressive.glassBorder
                clip: true
                onVisibleChanged: if (visible) suggestPop.start()
                PopFade {
                    id: suggestPop
                    target: suggestPanel
                    reduced: page.reduced
                    duration: 150
                }

                ListView {
                    id: suggestList
                    anchors.fill: parent
                    anchors.margins: 4
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    interactive: contentHeight > height
                    model: page.suggestRows

                    delegate: Rectangle {
                        width: suggestList.width
                        height: 40
                        radius: Expressive.shapeMd
                        readonly property bool historyItem: (modelData["kind"] || "") === "searchhistory"
                        color: index === page.suggestSelected
                            ? Expressive.primaryContainer
                            : (suggestMouse.containsMouse ? Expressive.hover : "transparent")

                        Text {
                            anchors.left: parent.left
                            anchors.leftMargin: 12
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
                            color: index === page.suggestSelected
                                ? Expressive.contentPrimaryContainer : Expressive.contentVariant
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 14
                        }
                        Text {
                            anchors.left: parent.left
                            anchors.leftMargin: 36
                            anchors.right: parent.historyItem ? parent.right : sugSub.left
                            anchors.rightMargin: parent.historyItem ? 46 : 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData["title"] || modelData["url"] || ""
                            color: index === page.suggestSelected
                                ? Expressive.contentPrimaryContainer : Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: 14
                            elide: Text.ElideRight
                        }
                        Text {
                            id: sugSub
                            visible: !parent.historyItem
                            anchors.right: parent.right
                            anchors.rightMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData["subtitle"] || ""
                            color: index === page.suggestSelected
                                ? Expressive.contentPrimaryContainer : Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 12
                        }
                        MouseArea {
                            id: suggestMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: {
                                page.suggestSelected = index
                                page.activateSuggest()
                            }
                        }
                        // Per-row delete button for search history entries.
                        // Declared after suggestMouse so it consumes the click.
                        Rectangle {
                            id: suggestDeleteBtn
                            objectName: "newTabHistoryDelete"
                            visible: parent.historyItem
                            anchors.right: parent.right
                            anchors.rightMargin: 6
                            anchors.verticalCenter: parent.verticalCenter
                            width: 28
                            height: 28
                            radius: Expressive.shapeFull
                            color: delHover.hovered
                                ? Expressive.error
                                : (deleteMouse.containsMouse ? Expressive.surfaceContainerHighest
                                                             : "transparent")
                            Text {
                                anchors.centerIn: parent
                                text: "\uE8BB"
                                color: delHover.hovered ? Expressive.contentError
                                                        : Expressive.contentVariant
                                font.family: "Segoe MDL2 Assets"
                                font.pixelSize: 10
                            }
                            MouseArea {
                                id: deleteMouse
                                anchors.fill: parent
                                acceptedButtons: Qt.LeftButton
                                hoverEnabled: true
                                onPressed: (mouse) => mouse.accepted = true
                                onClicked: (mouse) => {
                                    mouse.accepted = true
                                    browser.removeSearchHistoryTerm(modelData["title"] || "")
                                    newTabInput.forceActiveFocus()
                                    if ((newTabInput.text || "").trim().length > 0)
                                        page.refreshSuggest(newTabInput.text)
                                    else
                                        page.showHistory()
                                }
                            }
                            HoverHandler { id: delHover }
                        }
                    }
                }
            }
        }
        Timer {
            id: newTabDebounce
            interval: 150
            repeat: false
            onTriggered: page.refreshSuggest(newTabInput.text)
        }
        Connections {
            target: browser
            function onOmniboxSuggestionsUpdated(query, rows) {
                page.applyRemote(query, rows)
            }
        }

        Item { width: 1; height: 4 }

        Text {
            visible: page.sites.length > 0
            anchors.horizontalCenter: parent.horizontalCenter
            text: "常用站点"
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 12
            font.weight: Font.Medium
        }

        Flickable {
            id: topSitesFlick
            visible: page.sites.length > 0
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width
            height: 76
            contentWidth: topSitesRow.implicitWidth
            contentHeight: height
            interactive: contentWidth > width
            boundsBehavior: Flickable.StopAtBounds
            clip: true

            Row {
                id: topSitesRow
                spacing: 8
                x: Math.max(0, (topSitesFlick.width - implicitWidth) / 2)

            Repeater {
                model: page.sites
                delegate: Rectangle {
                    id: topSiteTile
                    width: 88
                    height: 76
                    radius: Expressive.shapeLg
                    color: tileHover.hovered ? Expressive.surfaceContainerHighest
                                             : Expressive.surfaceContainerLow

                    // HoverHandler tracks the whole tile (including the delete
                    // button) so the corner button doesn't make hover flicker.
                    HoverHandler {
                        id: tileHover
                        onHoveredChanged: if (hovered && browser) browser.warmUpActiveEngine()
                    }

                    FaviconBadge {
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.top: parent.top
                        anchors.topMargin: 10
                        size: 28
                        source: modelData.favicon || ""
                        label: modelData.host && modelData.host.length > 0
                            ? modelData.host.charAt(0) : "·"
                    }
                    Text {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 5
                        anchors.rightMargin: 5
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 8
                        horizontalAlignment: Text.AlignHCenter
                        text: modelData.title || modelData.host || ""
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 11
                        elide: Text.ElideRight
                    }
                    MouseArea {
                        id: tileMouse
                        anchors.fill: parent
                        onClicked: browser.openUrl(modelData.url)
                    }
                    // Declared last so it sits above tileMouse and consumes the
                    // click entirely (no event passthrough to the tile).
                    Rectangle {
                        id: tileDeleteBtn
                        width: 18
                        height: 18
                        radius: Expressive.shapeFull
                        anchors.right: parent.right
                        anchors.rightMargin: 3
                        anchors.top: parent.top
                        anchors.topMargin: 3
                        z: 10
                        visible: tileHover.hovered || delHover.hovered
                        color: delHover.hovered ? Expressive.error : Expressive.surfaceContainerHigh

                        Text {
                            anchors.centerIn: parent
                            text: "\uE8BB"
                            color: delHover.hovered ? Expressive.contentError : Expressive.contentVariant
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 8
                        }
                        MouseArea {
                            id: tileDeleteMouse
                            anchors.fill: parent
                            acceptedButtons: Qt.LeftButton
                            hoverEnabled: true
                            onPressed: (mouse) => mouse.accepted = true
                            onClicked: (mouse) => {
                                mouse.accepted = true
                                browser.removeTopSite(modelData.host)
                            }
                        }
                        HoverHandler { id: delHover }
                    }
                }
            }
            }
        }

        Row {
            visible: page.sites.length === 0
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8

            QuickChip {
                text: "设置"
                glyph: "\uE713"
                onClicked: browser.openInternal("settings")
            }
            QuickChip {
                text: "历史"
                glyph: "\uE81C"
                onClicked: browser.openInternal("history")
            }
            QuickChip {
                text: "书签"
                glyph: "\uE734"
                onClicked: browser.openInternal("bookmarks")
            }
            QuickChip {
                text: "下载"
                glyph: "\uE896"
                onClicked: browser.openInternal("downloads")
            }
        }
    }

    component QuickChip: Rectangle {
        property string text: ""
        property string glyph: ""
        signal clicked()
        implicitWidth: chipRow.implicitWidth + 24
        height: 32
        radius: Expressive.shapeFull
        color: chipMouse.containsMouse ? Expressive.surfaceContainerHighest : Expressive.surfaceContainerLow

        Row {
            id: chipRow
            anchors.centerIn: parent
            height: 18
            spacing: 6
            Text {
                anchors.verticalCenter: parent.verticalCenter
                height: 18
                verticalAlignment: Text.AlignVCenter
                text: parent.parent.glyph
                color: Expressive.contentVariant
                font.family: "Segoe MDL2 Assets"
                font.pixelSize: 13
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                height: 18
                verticalAlignment: Text.AlignVCenter
                text: parent.parent.text
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 13
            }
        }
        MouseArea {
            id: chipMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: parent.clicked()
        }
    }
}
