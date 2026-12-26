import QtQuick
import QtQuick.Window
import Breezer

// Tender-style "另存到" folder picker for image links.
// Reuses Tender's FilePickerWindow visual language (rounded card, breadcrumb,
// quick-places sidebar, card grid) with explicit file-name + suffix inputs.
Window {
    id: dlg
    objectName: "saveFileDialog"
    flags: Qt.Dialog | Qt.FramelessWindowHint | Qt.NoDropShadowWindowHint
    property var parentWindow: null
    transientParent: parentWindow
    color: "transparent"
    width: 920
    height: 640
    visible: browser ? browser.saveDialogVisible : false
    x: parentWindow ? parentWindow.x + Math.round((parentWindow.width - width) / 2) : 100
    y: parentWindow ? parentWindow.y + Math.round((parentWindow.height - height) / 2) : 100

    property string currentDir: ""
    property var entries: []
    property var places: []
    property var crumbs: []
    property string selectedPath: ""
    property string suggestedName: ""
    property string suggestedExt: ""
    readonly property string mode: browser ? browser.saveDialogMode : "save"
    readonly property bool isSave: mode === "save"
    readonly property bool isFolder: mode === "folder"
    readonly property bool isOpen: mode === "open"
    property string fullName: {
        var n = nameInput.text.trim()
        var e = extInput.text.trim().replace(/^\.+/, "")
        if (n.length === 0)
            return ""
        return e.length > 0 ? n + "." + e : n
    }

    function rebuildCrumbs() {
        var dir = dlg.currentDir.replace(/\\/g, "/")
        var out = []
        if (/^[A-Za-z]:/.test(dir)) {
            out.push({ "label": dir.substr(0, 2) + "\\", "path": dir.substr(0, 3) })
            var rest = dir.substr(3).split("/").filter(function(s) { return s.length > 0 })
            var acc = dir.substr(0, 2) + "/"
            for (var i = 0; i < rest.length; ++i) {
                acc += rest[i] + "/"
                out.push({ "label": rest[i], "path": acc })
            }
        } else if (dir.startsWith("/")) {
            out.push({ "label": "/", "path": "/" })
            var parts = dir.substr(1).split("/").filter(function(s) { return s.length > 0 })
            var acc2 = "/"
            for (var j = 0; j < parts.length; ++j) {
                acc2 += parts[j] + "/"
                out.push({ "label": parts[j], "path": acc2 })
            }
        }
        dlg.crumbs = out
    }

    function reload() {
        entries = browser ? browser.saveDialogEntries(dlg.currentDir) : []
        places = browser ? browser.saveDialogPlaces() : []
        rebuildCrumbs()
    }

    function navigate(dir) {
        dlg.selectedPath = ""
        browser.saveDialogSetDir(dir)
    }

    function enterEntry(entry) {
        if (!entry)
            return
        if (entry.isDir) {
            navigate(entry.path)
        } else {
            dlg.selectedPath = entry.path
            var n = entry.name || ""
            var dot = n.lastIndexOf(".")
            if (dot > 0) {
                nameInput.text = n.substr(0, dot)
                extInput.text = n.substr(dot + 1)
            } else {
                nameInput.text = n
            }
        }
    }

    function save() {
        if (isOpen || isFolder) {
            browser.pickerConfirm(isFolder ? dlg.currentDir : dlg.selectedPath)
            return
        }
        var n = nameInput.text.trim()
        if (n.length === 0)
            return
        browser.saveDialogConfirm(dlg.currentDir, n, extInput.text.trim())
    }

    onVisibleChanged: {
        if (visible && browser) {
            savePop.start()
            currentDir = browser.saveDialogDir
            suggestedName = browser.saveDialogName
            suggestedExt = browser.saveDialogExt
            if (isSave) {
                nameInput.text = browser.saveDialogName
                extInput.text = browser.saveDialogExt
            }
            selectedPath = ""
            reload()
            if (isSave) {
                Qt.callLater(function() {
                    if (dlg.visible) {
                        nameInput.forceActiveFocus()
                        nameInput.selectAll()
                    }
                })
            }
        }
    }

    PopFade {
        id: savePop
        target: saveCard
        reduced: browser ? browser.reducedMotion : false
        duration: 170
    }

    Connections {
        target: browser
        function onSaveDialogChanged() {
            if (!browser || !browser.saveDialogVisible)
                return
            if (browser.saveDialogDir !== dlg.currentDir) {
                dlg.currentDir = browser.saveDialogDir
                dlg.selectedPath = ""
                dlg.reload()
            }
        }
    }

    Shortcut { sequence: "Esc"; enabled: dlg.visible; onActivated: browser.closeSaveDialog() }

    Rectangle {
        id: saveCard
        anchors.fill: parent
        radius: Expressive.shapeXl
        color: Expressive.surfaceContainerHigh
        border.width: 1
        border.color: Expressive.glassBorder
        clip: true

        // ---- header ----
        Item {
            id: header
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: 64

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 24
                anchors.bottom: subTitle.top
                anchors.bottomMargin: 4
                text: browser ? browser.saveDialogTitle : "另存到"
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 20
                font.weight: Font.DemiBold
            }
            Text {
                id: subTitle
                anchors.left: parent.left
                anchors.leftMargin: 24
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 10
                width: parent.width - 90
                text: {
                    if (!browser)
                        return ""
                    if (browser.saveDialogUrl.length > 0)
                        return browser.saveDialogUrl
                    if (dlg.isOpen && browser.saveDialogFilter.length > 0)
                        return dlg.currentDir + "  ·  筛选：" + browser.saveDialogFilter
                    return dlg.currentDir
                }
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 12
                elide: Text.ElideMiddle
            }
            Rectangle {
                width: 32
                height: 32
                radius: Expressive.shapeFull
                anchors.right: parent.right
                anchors.rightMargin: 18
                anchors.verticalCenter: parent.verticalCenter
                color: closeMouse.containsMouse ? Expressive.hover : "transparent"
                Text {
                    anchors.centerIn: parent
                    text: "\uE8BB"
                    color: Expressive.content
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 12
                }
                MouseArea {
                    id: closeMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: browser.closeSaveDialog()
                }
            }
        }

        // ---- breadcrumb toolbar ----
        Item {
            id: toolbar
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: header.bottom
            anchors.leftMargin: 18
            anchors.rightMargin: 18
            height: 44

            Rectangle {
                anchors.fill: parent
                radius: Expressive.shapeFull
                color: Expressive.surfaceContainerLow

                Row {
                    anchors.left: parent.left
                    anchors.leftMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    // up
                    Rectangle {
                        width: 34
                        height: 34
                        radius: Expressive.shapeFull
                        color: upMouse.containsMouse ? Expressive.hover : "transparent"
                        Text {
                            anchors.centerIn: parent
                            text: "\uE74A"
                            color: Expressive.content
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 12
                        }
                        MouseArea {
                            id: upMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: browser.saveDialogUp()
                        }
                    }
                    Repeater {
                        model: dlg.crumbs
                        delegate: Row {
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 2
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: index > 0 ? "\uE76C" : ""
                                color: Expressive.contentVariant
                                font.family: "Segoe MDL2 Assets"
                                font.pixelSize: 8
                            }
                            Rectangle {
                                height: 30
                                width: crumbLabel.implicitWidth + 16
                                radius: Expressive.shapeFull
                                color: crumbMouse.containsMouse ? Expressive.hover : "transparent"
                                Text {
                                    id: crumbLabel
                                    anchors.centerIn: parent
                                    text: modelData.label
                                    color: Expressive.content
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: 13
                                }
                                MouseArea {
                                    id: crumbMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: dlg.navigate(modelData.path)
                                }
                            }
                        }
                    }
                }
            }
        }

        // ---- sidebar + card grid ----
        Item {
            id: body
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: toolbar.bottom
            anchors.bottom: footer.top
            anchors.margins: 18
            anchors.bottomMargin: 0

            // sidebar
            Rectangle {
                id: sidebar
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: 168
                radius: Expressive.shapeLgInc
                color: Expressive.surfaceContainerLow
                clip: true

                Flickable {
                    anchors.fill: parent
                    anchors.margins: 8
                    contentWidth: width
                    contentHeight: placeCol.implicitHeight
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds

                    Column {
                        id: placeCol
                        width: parent.width
                        spacing: 2
                        Repeater {
                            model: dlg.places
                            delegate: Rectangle {
                                width: placeCol.width
                                height: 36
                                radius: Expressive.shapeMd
                                color: dlg.currentDir === modelData.path
                                    ? Expressive.primaryContainer
                                    : (placeMouse.containsMouse ? Expressive.hover : "transparent")
                                Row {
                                    anchors.left: parent.left
                                    anchors.leftMargin: 10
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 8
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: modelData.glyph
                                        color: dlg.currentDir === modelData.path
                                            ? Expressive.contentPrimaryContainer : Expressive.contentVariant
                                        font.family: "Segoe MDL2 Assets"
                                        font.pixelSize: 14
                                    }
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: modelData.label
                                        color: dlg.currentDir === modelData.path
                                            ? Expressive.contentPrimaryContainer : Expressive.content
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: 13
                                        elide: Text.ElideRight
                                        width: 100
                                    }
                                }
                                MouseArea {
                                    id: placeMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: dlg.navigate(modelData.path)
                                }
                            }
                        }
                    }
                }
            }

            // content card
            Rectangle {
                anchors.left: sidebar.right
                anchors.leftMargin: 12
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                radius: Expressive.shapeLgInc
                color: Expressive.surfaceContainerLow
                border.width: 1
                border.color: Expressive.outlineVariant
                clip: true

                Text {
                    visible: dlg.entries.length === 0
                    anchors.centerIn: parent
                    text: "此文件夹为空"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 13
                }

                GridView {
                    id: entryGrid
                    anchors.fill: parent
                    anchors.margins: 10
                    clip: true
                    cellWidth: 134
                    cellHeight: 104
                    boundsBehavior: Flickable.StopAtBounds
                    model: dlg.entries

                    delegate: Rectangle {
                        id: card
                        x: 5
                        y: 5
                        width: entryGrid.cellWidth - 10
                        height: entryGrid.cellHeight - 10
                        radius: Expressive.shapeMd
                        color: dlg.selectedPath === modelData.path
                            ? Expressive.primaryContainer
                            : (cardHover.hovered ? Expressive.hover
                                                 : Expressive.surfaceContainer)
                        border.width: cardHover.hovered ? 1 : 0
                        border.color: Expressive.glassBorder

                        HoverHandler { id: cardHover }

                        Text {
                            id: cardIcon
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.top: parent.top
                            anchors.topMargin: 12
                            text: modelData.isDir ? "\uE8B7"
                                : (modelData.isImage ? "\uEB9F" : "\uE7C3")
                            color: dlg.selectedPath === modelData.path
                                ? Expressive.contentPrimaryContainer
                                : (modelData.isImage ? Expressive.primary : Expressive.contentVariant)
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 30
                        }
                        Text {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.leftMargin: 6
                            anchors.rightMargin: 6
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: 8
                            horizontalAlignment: Text.AlignHCenter
                            text: modelData.name
                            color: dlg.selectedPath === modelData.path
                                ? Expressive.contentPrimaryContainer : Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: 12
                            elide: Text.ElideMiddle
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                dlg.selectedPath = modelData.path
                                if (!modelData.isDir && dlg.isSave) {
                                    var n = modelData.name || ""
                                    var dot = n.lastIndexOf(".")
                                    if (dot > 0) {
                                        nameInput.text = n.substr(0, dot)
                                        extInput.text = n.substr(dot + 1)
                                    } else {
                                        nameInput.text = n
                                    }
                                    nameInput.forceActiveFocus()
                                    nameInput.selectAll()
                                }
                            }
                            onDoubleClicked: {
                                if (modelData.isDir) {
                                    dlg.enterEntry(modelData)
                                } else if (dlg.isSave) {
                                    dlg.enterEntry(modelData)
                                } else {
                                    browser.pickerConfirm(modelData.path)
                                }
                            }
                        }
                    }
                }
            }
        }

        // ---- footer: filename + suffix + actions ----
        Item {
            id: footer
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 84

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 1
                color: Expressive.outlineVariant
            }

            Row {
                anchors.left: parent.left
                anchors.leftMargin: 22
                anchors.right: parent.right
                anchors.rightMargin: 22
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10

                Text {
                    visible: dlg.isSave
                    anchors.verticalCenter: parent.verticalCenter
                    text: "文件名"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                }
                Rectangle {
                    visible: dlg.isSave
                    width: 300
                    height: 38
                    radius: Expressive.shapeFull
                    color: Expressive.surfaceContainerLow
                    border.width: nameInput.activeFocus ? 1.5 : 1
                    border.color: nameInput.activeFocus ? Expressive.primary
                                                        : Expressive.outlineVariant

                    TextInput {
                        id: nameInput
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        verticalAlignment: TextInput.AlignVCenter
                        color: Expressive.content
                        selectionColor: Expressive.primaryContainer
                        selectedTextColor: Expressive.contentPrimaryContainer
                        font.family: Expressive.fontFamily
                        font.pixelSize: 14
                        selectByMouse: true
                        clip: true
                        onAccepted: dlg.save()
                    }
                }

                Text {
                    visible: dlg.isSave
                    anchors.verticalCenter: parent.verticalCenter
                    text: "后缀"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                }
                Rectangle {
                    visible: dlg.isSave
                    width: 84
                    height: 38
                    radius: Expressive.shapeFull
                    color: Expressive.surfaceContainerLow
                    border.width: extInput.activeFocus ? 1.5 : 1
                    border.color: extInput.activeFocus ? Expressive.primary
                                                      : Expressive.outlineVariant
                    Row {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 10
                        spacing: 0
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "."
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 14
                        }
                        TextInput {
                            id: extInput
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 10
                            verticalAlignment: TextInput.AlignVCenter
                            color: Expressive.content
                            selectionColor: Expressive.primaryContainer
                            selectedTextColor: Expressive.contentPrimaryContainer
                            font.family: Expressive.fontFamily
                            font.pixelSize: 14
                            selectByMouse: true
                            clip: true
                            maximumLength: 12
                            onAccepted: dlg.save()
                        }
                    }
                }

                Text {
                    visible: !dlg.isSave
                    width: Math.max(100, parent.width - cancelBtn.width - saveBtn.width - 20)
                    anchors.verticalCenter: parent.verticalCenter
                    text: dlg.isFolder
                        ? "当前文件夹：" + dlg.currentDir
                        : (dlg.selectedPath.length > 0 ? "已选择：" + dlg.selectedPath
                                                       : "请选择文件")
                    color: dlg.selectedPath.length > 0 || dlg.isFolder
                        ? Expressive.content : Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 13
                    elide: Text.ElideMiddle
                }

                Item { width: dlg.isSave ? Math.max(0, parent.width - 676) : 0; height: 1 }

                Rectangle {
                    id: cancelBtn
                    width: 76
                    height: 38
                    radius: Expressive.shapeLg
                    color: cancelMouse.containsMouse ? Expressive.hover : "transparent"
                    border.width: 1
                    border.color: Expressive.outlineVariant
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
                        onClicked: browser.closeSaveDialog()
                    }
                }
                Rectangle {
                    id: saveBtn
                    readonly property bool canConfirm: dlg.isSave ? dlg.fullName.length > 0
                        : (dlg.isFolder ? true : dlg.selectedPath.length > 0)
                    width: Math.max(96, saveLabel.implicitWidth + 32)
                    height: 38
                    radius: Expressive.shapeLg
                    color: !canConfirm ? Expressive.surfaceContainerHighest
                        : (saveMouse.containsMouse ? Expressive.primary : Expressive.primaryContainer)
                    opacity: canConfirm ? 1.0 : 0.5
                    Text {
                        id: saveLabel
                        anchors.centerIn: parent
                        text: dlg.isSave ? "另存到" : (dlg.isFolder ? "选择此文件夹" : "打开")
                        color: saveMouse.containsMouse && canConfirm ? Expressive.contentPrimary
                                                                     : Expressive.contentPrimaryContainer
                        font.family: Expressive.fontFamily
                        font.pixelSize: 13
                        font.weight: Font.Medium
                    }
                    MouseArea {
                        id: saveMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: saveBtn.canConfirm
                        onClicked: dlg.save()
                    }
                }
            }

            // Final-name preview / hint line.
            Text {
                anchors.left: parent.left
                anchors.leftMargin: 22
                anchors.right: parent.right
                anchors.rightMargin: 22
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 4
                text: {
                    if (dlg.isSave)
                        return dlg.fullName.length > 0
                            ? "将保存为：" + dlg.fullName + "  ·  " + dlg.currentDir
                            : "请输入文件名"
                    if (dlg.isFolder)
                        return "将选择当前文件夹：" + dlg.currentDir
                    return dlg.selectedPath.length > 0
                        ? "将打开：" + dlg.selectedPath
                        : "双击文件夹进入，单击选择文件后点「打开」"
                }
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 11
                elide: Text.ElideMiddle
            }
        }
    }
}
