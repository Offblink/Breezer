import QtQuick
import QtQuick.Window
import Breezer

// Tender-family snap assist candidate panel. WindowShell's base snap hook
// calls host.showSnapAssist() after a left/right edge snap (mouse drag or
// snapWindow); ShellController fills the candidate list, positions this panel
// on the opposite half and maps DWM thumbnails onto the card placeholders.
Window {
    id: win
    objectName: "snapAssistWindow"
    title: "贴靠候选 — Breezer"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
           | Qt.NoDropShadowWindowHint
    color: "transparent"
    visibility: Window.Hidden

    readonly property var items: browser ? browser.snapAssistItems : []
    readonly property int currentIndex: browser ? browser.snapAssistIndex : 0
    readonly property bool reduced: browser ? browser.reducedMotion : false

    onVisibleChanged: if (visible) pop.start()

    Item {
        id: rootItem
        anchors.fill: parent
        focus: true
        transformOrigin: Item.Center

        PopFade {
            id: pop
            target: rootItem
            reduced: win.reduced
            duration: 160
        }

        Keys.onPressed: (event) => {
            if (!browser)
                return
            if (event.key === Qt.Key_Escape) {
                browser.snapAssistCancel()
                event.accepted = true
            } else if (event.key === Qt.Key_Up) {
                browser.snapAssistMove(-1)
                event.accepted = true
            } else if (event.key === Qt.Key_Down) {
                browser.snapAssistMove(1)
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter
                       || event.key === Qt.Key_Space) {
                browser.snapAssistCommit()
                event.accepted = true
            }
        }

        Rectangle {
            anchors.fill: parent
            radius: Expressive.shapeXl
            color: Expressive.glassRegularBg
            border.width: 1
            border.color: Expressive.glassBorder
        }

        Text {
            x: 16
            y: 10
            text: "贴靠到另一侧"
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.titleMedium.size
            font.weight: Expressive.type.titleMedium.weight
        }

        Text {
            x: 16
            y: 33
            text: "↑↓ 选择 · Enter 确认 · Esc 取消"
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.caption.size
        }

        Item {
            id: listArea
            x: 0
            y: 52
            width: parent.width
            height: parent.height - 52
            clip: true

            Text {
                visible: win.items.length === 0
                anchors.centerIn: parent
                text: "没有其他可贴靠的窗口"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }

            Repeater {
                model: win.items
                delegate: Item {
                    id: card
                    readonly property bool selected: index === win.currentIndex

                    x: 12
                    y: index * 114
                    width: win.width - 24
                    height: 108

                    scale: selected ? 1.0 : (cardMouse.containsMouse ? 1.02 : 0.97)
                    Behavior on scale {
                        NumberAnimation {
                            duration: win.reduced ? 1 : Expressive.motionExpressiveFastSpatial
                            easing.type: Easing.OutBack
                            easing.overshoot: Expressive.springOvershoot
                        }
                    }

                    Rectangle {
                        anchors.fill: parent
                        radius: Expressive.shapeLg
                        color: card.selected
                            ? Expressive.withAlpha(Expressive.primary, 0.30)
                            : (cardMouse.containsMouse
                               ? Expressive.withAlpha(Expressive.content, 0.10)
                               : "transparent")
                        border.width: card.selected ? 1.5 : (cardMouse.containsMouse ? 1 : 0)
                        border.color: card.selected
                            ? Expressive.withAlpha(Expressive.primary, 0.85)
                            : Expressive.withAlpha(Expressive.primary, 0.45)

                        Behavior on border.color {
                            ColorAnimation {
                                duration: win.reduced ? 1 : Expressive.motionExpressiveDefaultEffects
                            }
                        }

                        Behavior on color {
                            ColorAnimation {
                                duration: win.reduced ? 1 : Expressive.motionExpressiveDefaultEffects
                            }
                        }
                    }

                    // DWM thumbnail destination (synced with
                    // ShellController::updateSnapAssistThumbnails):
                    // panel logical (24, 52 + index*114 + 6), size 172x96.
                    Rectangle {
                        id: thumbPlaceholder
                        x: 12
                        y: 6
                        width: 172
                        height: 96
                        radius: Expressive.shapeMd
                        color: Expressive.surfaceContainerHighest
                        clip: true

                        Item {
                            anchors.centerIn: parent
                            width: 44
                            height: 32
                            Rectangle {
                                anchors.fill: parent
                                radius: 5
                                color: "transparent"
                                border.width: 1.6
                                border.color: Expressive.withAlpha(Expressive.contentVariant, 0.75)
                            }
                            Rectangle {
                                x: 4
                                y: 4
                                width: parent.width - 8
                                height: 1.5
                                radius: 0.75
                                color: Expressive.withAlpha(Expressive.contentVariant, 0.55)
                            }
                        }
                    }

                    Rectangle {
                        x: 196
                        y: 16
                        width: 20
                        height: 20
                        radius: Expressive.shapeSm
                        color: Expressive.surfaceContainerHigh

                        Text {
                            anchors.centerIn: parent
                            text: {
                                var t = modelData.title || ""
                                return t.length > 0 ? t.charAt(0).toUpperCase() : "·"
                            }
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                        }
                    }

                    Text {
                        x: 196
                        y: 42
                        width: parent.width - 208
                        height: 48
                        text: modelData.title || ""
                        elide: Text.ElideRight
                        maximumLineCount: 2
                        wrapMode: Text.Wrap
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelLarge.size
                        font.weight: Expressive.type.labelLarge.weight
                    }

                    MouseArea {
                        id: cardMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            if (!browser)
                                return
                            browser.snapAssistSelect(index)
                            browser.snapAssistCommit()
                        }
                    }
                }
            }
        }
    }

    onActiveChanged: {
        if (active)
            rootItem.forceActiveFocus()
    }

    onVisibilityChanged: {
        if (visible)
            rootItem.forceActiveFocus()
    }
}
