import QtQuick
import Breezer

// Shared M3-style toggle switch (44×24, shapeFull, 150ms knob slide).
// Track uses `primary` when on (tuned accent), `contentPrimary` knob; hover /
// pressed feedback, and Tab focus with a focus ring + Space/Enter activation.
Rectangle {
    id: toggle
    property bool checked: false
    property bool hovered: toggleMouse.containsMouse
    property bool pressed: toggleMouse.pressed
    signal toggled(bool value)

    width: 44
    height: 24
    radius: Expressive.shapeFull
    activeFocusOnTab: true
    color: checked ? Expressive.primary : Expressive.surfaceContainerHighest
    border.width: checked ? 0 : 1
    border.color: Expressive.outline

    // Keyboard focus ring, drawn outside the track.
    Rectangle {
        anchors.fill: parent
        anchors.margins: -3
        radius: Expressive.shapeFull
        color: "transparent"
        border.width: 2
        border.color: Expressive.primary
        visible: toggle.activeFocus
    }

    // Hover / press overlay (leaves the tuned track colour intact).
    Rectangle {
        anchors.fill: parent
        radius: Expressive.shapeFull
        color: toggle.pressed ? Expressive.press : Expressive.hover
        visible: toggle.hovered || toggle.pressed
    }

    Rectangle {
        id: knob
        x: toggle.checked ? toggle.width - width - 3 : 3
        y: 3
        width: 18
        height: 18
        radius: Expressive.shapeFull
        color: toggle.checked ? Expressive.contentPrimary : Expressive.contentVariant
        scale: toggle.pressed ? 1.10 : (toggle.hovered ? 1.06 : 1.0)

        Behavior on x {
            NumberAnimation {
                duration: Expressive.motionExpressiveFastEffects
                easing.type: Easing.OutCubic
            }
        }
        Behavior on scale {
            NumberAnimation { duration: Expressive.motionExpressiveFastEffects }
        }
    }

    MouseArea {
        id: toggleMouse
        anchors.fill: parent
        hoverEnabled: true
        onClicked: toggle.toggled(!toggle.checked)
    }

    Keys.onPressed: (event) => {
        if (event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            toggle.toggled(!toggle.checked)
            event.accepted = true
        }
    }
}
