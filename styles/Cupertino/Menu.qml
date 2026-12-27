import QtQuick
import QtQuick.Templates as T

T.Menu {
    id: control
    implicitWidth: 260
    implicitHeight: Math.max(44, implicitContentHeight + topPadding + bottomPadding)
    margins: 12
    verticalPadding: 8
    transformOrigin: Item.TopRight
    delegate: MenuItem {}
    enter: Transition {
        NumberAnimation { property: "scale"; from: 0.6; to: 1; easing.type: Easing.OutQuint; duration: 220 }
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 120 }
    }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 120 } }
    contentItem: ListView {
        implicitHeight: contentHeight
        model: control.contentModel
        interactive: contentHeight > height
        clip: true
        currentIndex: control.currentIndex
    }
    background: GlassPanel { radius: 26; blur: 40 }
    T.Overlay.modal: Rectangle { color: "transparent" }
}
