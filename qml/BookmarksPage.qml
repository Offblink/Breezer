import QtQuick
import Breezer

Item {
    id: page
    objectName: "bookmarksPage"
    anchors.fill: parent

    readonly property var source: browser ? browser.allBookmarks : []
    readonly property int contentX: Math.max(24, Math.round((width - 880) / 2))
    readonly property int contentW: Math.min(880, width - 48)
    property var rows: []
    property bool filteredEmpty: false
    // Folder manager overlay state (nested tree: create/rename/move/delete).
    property bool folderDialogOpen: false
    property int selectedFolderId: 0
    property string newFolderName: ""
    property string editFolderName: ""
    property int moveIndex: 0
    property bool deleteConfirm: false

    function folderById(id) {
        var fs = browser ? browser.folders : []
        for (var i = 0; i < fs.length; ++i) {
            if (fs[i].id === id)
                return fs[i]
        }
        return null
    }
    function selectFolder(id) {
        selectedFolderId = id
        var f = folderById(id)
        editFolderName = f ? f.name : ""
        deleteConfirm = false
    }
    function openFolderDialog() {
        folderDialogOpen = true
        newFolderName = ""
        var fs = browser ? browser.folders : []
        selectFolder(fs.length > 0 ? fs[0].id : 0)
    }
    function folderParentName(id) {
        var f = folderById(id)
        if (!f)
            return "书签栏"
        if (f.parentId === 0)
            return "书签栏"
        var p = folderById(f.parentId)
        return p ? p.path : "书签栏"
    }
    function cycleFolderParent() {
        if (selectedFolderId <= 0)
            return
        var targets = browser.folderMoveTargets(selectedFolderId)
        if (targets.length === 0)
            return
        moveIndex = (moveIndex + 1) % targets.length
        browser.moveFolder(selectedFolderId, targets[moveIndex].id)
        deleteConfirm = false
    }

    Component.onCompleted: rebuild()
    Connections {
        target: browser
        function onBookmarksChanged() { page.rebuild() }
    }

    function rebuild() {
        var src = browser ? browser.allBookmarks : []
        var q = searchInput.text.trim().toLowerCase()
        var out = []
        for (var i = 0; i < src.length; ++i) {
            var it = src[i]
            var title = it.title || it.url || ""
            var url = it.url || ""
            if (q.length > 0 && title.toLowerCase().indexOf(q) < 0
                && url.toLowerCase().indexOf(q) < 0
                && (it.folderName || "").toLowerCase().indexOf(q) < 0)
                continue
            var host = it.host || ""
            out.push({
                "id": it.id,
                "title": title,
                "url": url,
                "host": host,
                "folderName": it.folderName || "书签栏",
                "favicon": it.favicon || "",
                "letter": host.length > 0 ? host.charAt(0).toUpperCase() : "书"
            })
        }
        filteredEmpty = out.length === 0 && src.length > 0
        rows = out
    }

    Rectangle {
        anchors.fill: parent
        color: Expressive.surface
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: searchInput.focus = false
    }

    Item {
        id: header
        x: page.contentX
        y: 32
        width: page.contentW
        height: 64

        Column {
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            Text {
                text: "书签"
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 32
                font.weight: Font.Normal
            }
            Text {
                text: (browser ? browser.allBookmarks.length : 0) + " 个书签 · 搜索、编辑、打开或删除"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: 13
            }
        }

        PrimaryButton {
            id: addBookmarkBtn
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: "添加书签"
            onClicked: browser.newBookmark()
        }
        PrimaryButton {
            anchors.right: addBookmarkBtn.left
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            text: "管理文件夹…"
            onClicked: page.openFolderDialog()
        }
    }

    InternalNav {
        x: page.contentX
        y: 100
        width: page.contentW
        current: "bookmarks"
    }

    Rectangle {
        id: searchBox
        x: page.contentX
        y: 148
        width: page.contentW
        height: 40
        radius: Expressive.shapeLg
        color: Expressive.surfaceContainerHigh
        border.width: searchInput.activeFocus ? 2 : 1
        border.color: searchInput.activeFocus ? Expressive.primary : Expressive.outlineVariant

        Text {
            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            text: "\uE721"
            color: Expressive.contentVariant
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 14
        }
        TextInput {
            id: searchInput
            anchors.left: parent.left
            anchors.leftMargin: 38
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            verticalAlignment: TextInput.AlignVCenter
            color: Expressive.content
            selectionColor: Expressive.primaryContainer
            selectedTextColor: Expressive.contentPrimaryContainer
            font.family: Expressive.fontFamily
            font.pixelSize: 14
            clip: true
            onTextEdited: page.rebuild()
            Keys.onEscapePressed: {
                text = ""
                page.rebuild()
                focus = false
            }
        }
        Text {
            visible: searchInput.text.length === 0
            anchors.left: searchInput.left
            anchors.verticalCenter: parent.verticalCenter
            text: "搜索书签"
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 14
        }
    }

    Column {
        visible: page.source.length === 0
        anchors.centerIn: parent
        anchors.verticalCenterOffset: 40
        spacing: 8
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "\uE734"
            color: Expressive.withAlpha(Expressive.contentVariant, 0.3)
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 40
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "还没有书签"
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 22
            font.weight: Font.Medium
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "在网页上按 Ctrl+D，或点击右上角「添加书签」"
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 14
        }
    }
    Text {
        visible: page.filteredEmpty
        anchors.centerIn: parent
        anchors.verticalCenterOffset: 40
        text: "没有匹配的书签"
        color: Expressive.contentVariant
        font.family: Expressive.fontFamily
        font.pixelSize: 16
    }

    ListView {
        id: bookmarkList
        visible: page.rows.length > 0
        x: page.contentX
        y: searchBox.y + searchBox.height + 12
        width: page.contentW
        height: page.height - y - 24
        clip: true
        model: page.rows
        boundsBehavior: Flickable.StopAtBounds
        spacing: 2

        delegate: Rectangle {
            width: bookmarkList.width
            height: 56
            radius: Expressive.shapeMd
            color: rowMouse.containsMouse ? Expressive.hover : "transparent"

            FaviconBadge {
                id: fav
                anchors.left: parent.left
                anchors.leftMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                size: 20
                source: modelData.favicon || ""
                label: modelData.letter || ""
            }

            Column {
                anchors.left: fav.right
                anchors.leftMargin: 12
                anchors.right: rowActions.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    width: parent.width
                    text: modelData.title
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: 15
                    elide: Text.ElideRight
                }
                Text {
                    width: parent.width
                    text: modelData.url
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: 12
                    elide: Text.ElideMiddle
                }
            }

            Row {
                id: rowActions
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                visible: rowMouse.containsMouse || editMouse.containsMouse || delMouse.containsMouse

                Rectangle {
                    width: folderText.implicitWidth + 16
                    height: 24
                    radius: Expressive.shapeSm
                    color: Expressive.surfaceContainerHigh
                    Text {
                        id: folderText
                        anchors.centerIn: parent
                        text: modelData.folderName
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: 11
                    }
                }

                Rectangle {
                    width: 32
                    height: 32
                    radius: Expressive.shapeFull
                    color: editMouse.containsMouse ? Expressive.hover : "transparent"
                    Text {
                        anchors.centerIn: parent
                        text: "\uE70F"
                        color: Expressive.contentVariant
                        font.family: "Segoe MDL2 Assets"
                        font.pixelSize: 12
                    }
                    MouseArea {
                        id: editMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: browser.openBookmarkEditor(modelData.id)
                    }
                }
                Rectangle {
                    width: 32
                    height: 32
                    radius: Expressive.shapeFull
                    color: delMouse.containsMouse ? Expressive.error : "transparent"
                    Text {
                        anchors.centerIn: parent
                        text: "\uE74D"
                        color: delMouse.containsMouse ? Expressive.contentError : Expressive.contentVariant
                        font.family: "Segoe MDL2 Assets"
                        font.pixelSize: 12
                    }
                    MouseArea {
                        id: delMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: browser.deleteBookmark(modelData.id)
                    }
                }
            }

            MouseArea {
                id: rowMouse
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                z: -1
                onClicked: (mouse) => {
                    browser.newTab(modelData.url)
                }
            }
        }
    }

    // ---- folder manager overlay: nested tree, rename / move / delete ----
    Rectangle {
        id: folderOverlay
        visible: page.folderDialogOpen
        anchors.fill: parent
        z: 100
        color: Expressive.scrim
        onVisibleChanged: if (visible) folderOverlayPop.start()
        ParallelAnimation {
            id: folderOverlayPop
            NumberAnimation {
                target: folderOverlay
                property: "opacity"
                from: 0
                to: 1
                duration: browser && browser.reducedMotion ? 1 : 160
                easing.type: Easing.OutCubic
            }
            NumberAnimation {
                target: folderDialogCard
                property: "scale"
                from: 0.94
                to: 1
                duration: browser && browser.reducedMotion ? 1 : 180
                easing.type: Easing.OutCubic
            }
        }

        MouseArea {
            anchors.fill: parent
            onClicked: page.folderDialogOpen = false
        }

        Rectangle {
            id: folderDialogCard
            width: Math.min(600, page.width - 48)
            height: Math.min(620, page.height - 64)
            anchors.centerIn: parent
            radius: Expressive.shapeXl
            color: Expressive.surfaceContainer
            border.width: 1
            border.color: Expressive.glassBorder

            MouseArea { anchors.fill: parent } // swallow clicks behind the card

            Column {
                id: fmCol
                anchors.fill: parent
                anchors.margins: 20
                spacing: 10

                Row {
                    width: parent.width
                    Text {
                        width: parent.width - 36
                        text: "管理文件夹"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 18
                        font.weight: Font.Medium
                    }
                    Rectangle {
                        width: 28
                        height: 28
                        radius: Expressive.shapeFull
                        color: fmCloseMouse.containsMouse ? Expressive.hover : "transparent"
                        Text {
                            anchors.centerIn: parent
                            text: "\uE8BB"
                            color: Expressive.contentVariant
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 10
                        }
                        MouseArea {
                            id: fmCloseMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: page.folderDialogOpen = false
                        }
                    }
                }

                // New folder under the selected folder (root when none selected).
                Row {
                    width: parent.width
                    spacing: 8
                    Rectangle {
                        width: parent.width - fmCreateBtn.width - 8
                        height: 36
                        radius: Expressive.shapeLg
                        color: Expressive.surfaceContainerHigh
                        border.width: 1
                        border.color: fmNewInput.activeFocus ? Expressive.primary : Expressive.outlineVariant
                        TextInput {
                            id: fmNewInput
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
                            text: page.newFolderName
                            onTextEdited: page.newFolderName = text
                            Keys.onReturnPressed: fmCreateBtn.create()
                        }
                        Text {
                            visible: fmNewInput.text.length === 0
                            anchors.left: parent.left
                            anchors.leftMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            text: "新文件夹名称（建在选中文件夹下）"
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 13
                        }
                    }
                    Rectangle {
                        id: fmCreateBtn
                        width: 88
                        height: 36
                        radius: Expressive.shapeLg
                        color: fmCreateMouse.containsMouse ? Expressive.primary : Expressive.primaryContainer
                        function create() {
                            var name = page.newFolderName.trim()
                            if (name.length === 0)
                                return
                            var parentId = page.selectedFolderId > 0 ? page.selectedFolderId : 0
                            var id = browser.createFolder(name, parentId)
                            if (id > 0) {
                                page.newFolderName = ""
                                fmNewInput.text = ""
                                page.selectFolder(id)
                            }
                        }
                        Text {
                            anchors.centerIn: parent
                            text: "新建"
                            color: fmCreateMouse.containsMouse ? Expressive.contentPrimary
                                                               : Expressive.contentPrimaryContainer
                            font.family: Expressive.fontFamily
                            font.pixelSize: 13
                            font.weight: Font.Medium
                        }
                        MouseArea {
                            id: fmCreateMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: fmCreateBtn.create()
                        }
                    }
                }

                // Folder tree list.
                Rectangle {
                    width: parent.width
                    height: parent.height - 240
                    radius: Expressive.shapeLg
                    color: Expressive.surfaceContainerLow
                    border.width: 1
                    border.color: Expressive.outlineVariant
                    clip: true

                    Text {
                        visible: (!browser || browser.folders.length === 0)
                        anchors.centerIn: parent
                        text: "还没有文件夹"
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: 13
                    }

                    Flickable {
                        anchors.fill: parent
                        anchors.margins: 6
                        contentWidth: width
                        contentHeight: fmFolderList.implicitHeight
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds

                        Column {
                            id: fmFolderList
                            width: parent.width
                            spacing: 2
                            Repeater {
                                model: browser ? browser.folders : []
                                delegate: Rectangle {
                                    width: fmFolderList.width
                                    height: 34
                                    radius: Expressive.shapeSm
                                    color: page.selectedFolderId === modelData.id
                                        ? Expressive.primaryContainer
                                        : (fmRowMouse.containsMouse ? Expressive.hover : "transparent")
                                    Text {
                                        anchors.left: parent.left
                                        anchors.leftMargin: 10 + (modelData.depth || 0) * 16
                                        anchors.right: parent.right
                                        anchors.rightMargin: 10
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: modelData.name
                                        color: page.selectedFolderId === modelData.id
                                            ? Expressive.contentPrimaryContainer : Expressive.content
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: 14
                                        elide: Text.ElideRight
                                    }
                                    MouseArea {
                                        id: fmRowMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        onClicked: page.selectFolder(modelData.id)
                                    }
                                }
                            }
                        }
                    }
                }

                // Selected folder actions: rename / move / delete.
                Column {
                    width: parent.width
                    spacing: 8
                    visible: page.selectedFolderId > 0

                    Row {
                        width: parent.width
                        spacing: 8
                        Rectangle {
                            width: parent.width - fmActions.width - 8
                            height: 36
                            radius: Expressive.shapeLg
                            color: Expressive.surfaceContainerHigh
                            border.width: 1
                            border.color: fmEditInput.activeFocus ? Expressive.primary : Expressive.outlineVariant
                            TextInput {
                                id: fmEditInput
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
                                text: page.editFolderName
                                onTextEdited: page.editFolderName = text
                                Keys.onReturnPressed: browser.renameFolder(page.selectedFolderId, page.editFolderName)
                            }
                        }
                        Row {
                            id: fmActions
                            spacing: 6
                            Rectangle {
                                width: 64
                                height: 36
                                radius: Expressive.shapeLg
                                color: fmRenameMouse.containsMouse ? Expressive.primary : Expressive.primaryContainer
                                Text {
                                    anchors.centerIn: parent
                                    text: "重命名"
                                    color: fmRenameMouse.containsMouse ? Expressive.contentPrimary
                                                                       : Expressive.contentPrimaryContainer
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: 12
                                    font.weight: Font.Medium
                                }
                                MouseArea {
                                    id: fmRenameMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: {
                                        if (browser.renameFolder(page.selectedFolderId, page.editFolderName))
                                            page.deleteConfirm = false
                                    }
                                }
                            }
                            Rectangle {
                                width: 48
                                height: 36
                                radius: Expressive.shapeLg
                                color: fmDeleteMouse.containsMouse ? Expressive.error : Expressive.surfaceContainerHigh
                                Text {
                                    anchors.centerIn: parent
                                    text: page.deleteConfirm ? "确认" : "删除"
                                    color: fmDeleteMouse.containsMouse || page.deleteConfirm
                                        ? Expressive.contentError : Expressive.error
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: 12
                                }
                                MouseArea {
                                    id: fmDeleteMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: {
                                        if (!page.deleteConfirm) {
                                            page.deleteConfirm = true
                                            return
                                        }
                                        var id = page.selectedFolderId
                                        page.deleteConfirm = false
                                        browser.deleteFolder(id)
                                        var fs = browser.folders
                                        page.selectFolder(fs.length > 0 ? fs[0].id : 0)
                                    }
                                }
                            }
                        }
                    }
                    Row {
                        width: parent.width
                        spacing: 8
                        Text {
                            width: parent.width - fmMoveBtn.width - 8
                            anchors.verticalCenter: parent.verticalCenter
                            text: "当前位于：" + page.folderParentName(page.selectedFolderId)
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 12
                            elide: Text.ElideMiddle
                        }
                        Rectangle {
                            id: fmMoveBtn
                            width: 96
                            height: 32
                            radius: Expressive.shapeLg
                            color: fmMoveMouse.containsMouse ? Expressive.surfaceContainerHighest : Expressive.surfaceContainerHigh
                            border.width: 1
                            border.color: Expressive.outlineVariant
                            Text {
                                anchors.centerIn: parent
                                text: "移到下一个…"
                                color: Expressive.content
                                font.family: Expressive.fontFamily
                                font.pixelSize: 12
                            }
                            MouseArea {
                                id: fmMoveMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: page.cycleFolderParent()
                            }
                        }
                    }
                }
            }
        }
    }

    component PrimaryButton: Rectangle {
        property string text: ""
        signal clicked()
        implicitWidth: label.implicitWidth + 28
        height: 36
        radius: Expressive.shapeLg
        color: btnMouse.containsMouse ? Expressive.primary : Expressive.primaryContainer
        Text {
            id: label
            anchors.centerIn: parent
            text: parent.text
            color: btnMouse.containsMouse ? Expressive.contentPrimary
                                          : Expressive.contentPrimaryContainer
            font.family: Expressive.fontFamily
            font.pixelSize: 13
            font.weight: Font.Medium
        }
        MouseArea {
            id: btnMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: parent.clicked()
        }
    }
}
