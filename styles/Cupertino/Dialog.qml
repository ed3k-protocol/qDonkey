import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls.Basic as B

// iOS alert: title on the left, capsule buttons side by side
T.Dialog {
    id: control
    // a set width: following a wrapped text's own would go up to the screen's edges
    implicitWidth: Math.min(340, parent ? parent.width - 48 : 340)
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
                    + (implicitHeaderHeight > 0 ? implicitHeaderHeight + spacing : 0)
                    + (implicitFooterHeight > 0 ? implicitFooterHeight + spacing : 0)
    modal: true
    horizontalPadding: 22
    topPadding: 8
    bottomPadding: 12
    enter: Transition {
        NumberAnimation { property: "scale"; from: 1.15; to: 1; easing.type: Easing.OutQuint; duration: 240 }
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 150 }
    }
    exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 150 } }
    background: GlassPanel { radius: 34; blur: 60; color: Ios.sheet }
    header: B.Label {
        text: control.title
        visible: control.title.length > 0
        leftPadding: 22
        rightPadding: 22
        topPadding: 22
        bottomPadding: 2
        wrapMode: Text.Wrap
        font.pixelSize: 17
        font.weight: Font.DemiBold
    }
    footer: DialogButtonBox { visible: count > 0 }
    T.Overlay.modal: Rectangle {
        color: Ios.dim
        Behavior on opacity { NumberAnimation { duration: 150 } }
    }
}
