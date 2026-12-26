import QtQuick
import Breezer

// Shared popup/dialog appearance animation: fade + slight scale-in.
// Use `onVisibleChanged: if (visible) pop.start()` on the owning window and
// `PopFade { id: pop; target: card; reduced: ... }`.
ParallelAnimation {
    id: root
    property Item target: null
    property bool reduced: false
    property real duration: 160
    property real fromScale: 0.94

    NumberAnimation {
        target: root.target
        property: "opacity"
        from: 0
        to: 1
        duration: root.reduced ? 1 : root.duration
        easing.type: Easing.OutCubic
    }
    NumberAnimation {
        target: root.target
        property: "scale"
        from: root.fromScale
        to: 1
        duration: root.reduced ? 1 : root.duration + 20
        easing.type: Easing.OutCubic
    }
}
