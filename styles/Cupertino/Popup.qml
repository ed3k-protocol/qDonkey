import QtQuick
import QtQuick.Templates as T

T.Popup {
    id: control
    implicitWidth: implicitContentWidth + leftPadding + rightPadding
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
    padding: 22
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 150 } }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 150 } }
    background: GlassPanel { radius: 34; blur: 60; color: Ios.sheet }
    T.Overlay.modal: Rectangle { color: Ios.dim }
}
