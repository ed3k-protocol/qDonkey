import QtQuick
import QtQuick.Templates as T

// sheet with a grabber (from below), side panel otherwise
T.Drawer {
    id: control
    readonly property bool sheet: edge === Qt.BottomEdge
    parent: T.Overlay.overlay
    implicitWidth: implicitContentWidth + leftPadding + rightPadding
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
    topPadding: sheet ? 18 : SafeArea.margins.top
    bottomPadding: SafeArea.margins.bottom
    enter: Transition { SmoothedAnimation { velocity: 5 } }
    exit: Transition { SmoothedAnimation { velocity: 5 } }
    background: Rectangle {
        color: Ios.sheet
        topLeftRadius: control.edge === Qt.LeftEdge ? 0 : 38
        topRightRadius: control.edge === Qt.RightEdge ? 0 : 38
        bottomLeftRadius: control.edge === Qt.RightEdge ? 38 : 0
        bottomRightRadius: control.edge === Qt.LeftEdge ? 38 : 0
        Rectangle {
            visible: control.sheet
            anchors.horizontalCenter: parent.horizontalCenter
            y: 6
            width: 36
            height: 5
            radius: 2.5
            color: Ios.tertiary
        }
    }
    T.Overlay.modal: Rectangle {
        color: Ios.dim
        Behavior on opacity { NumberAnimation { duration: 150 } }
    }
}
