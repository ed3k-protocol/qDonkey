import QtQuick
import QtQuick.Templates as T

// bottom sheet with its drag handle, side sheet otherwise
T.Drawer {
    id: control
    readonly property bool sheet: edge === Qt.BottomEdge
    parent: T.Overlay.overlay
    implicitWidth: implicitContentWidth + leftPadding + rightPadding
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
    topPadding: sheet ? 32 : SafeArea.margins.top
    bottomPadding: SafeArea.margins.bottom
    enter: Transition { SmoothedAnimation { velocity: 5 } }
    exit: Transition { SmoothedAnimation { velocity: 5 } }
    background: Rectangle {
        color: You.surfaceContainer
        topLeftRadius: control.edge === Qt.LeftEdge ? 0 : 28
        topRightRadius: control.edge === Qt.RightEdge ? 0 : 28
        bottomLeftRadius: control.edge === Qt.RightEdge ? 28 : 0
        bottomRightRadius: control.edge === Qt.LeftEdge ? 28 : 0
        Rectangle {
            visible: control.sheet
            anchors.horizontalCenter: parent.horizontalCenter
            y: 14
            width: 32
            height: 4
            radius: 2
            color: You.surfaceVariantText
            opacity: 0.4
        }
    }
    T.Overlay.modal: Rectangle {
        color: "#52000000"
        Behavior on opacity { NumberAnimation { duration: 150 } }
    }
}
