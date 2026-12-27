import QtQuick
import QtQuick.Templates as T

// primary tabs
T.TabBar {
    id: control
    implicitWidth: implicitContentWidth + leftPadding + rightPadding
    implicitHeight: 48
    contentItem: ListView {
        model: control.contentModel
        currentIndex: control.currentIndex
        spacing: control.spacing
        orientation: ListView.Horizontal
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 250
        highlightResizeDuration: 0
        highlight: Item {
            z: 2
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                y: parent.height - height
                width: Math.max(24, (control.currentItem?.contentItem?.contentWidth ?? 0))
                height: 3
                topLeftRadius: 3
                topRightRadius: 3
                color: You.primary
            }
        }
    }
    background: Item {
        Rectangle {
            y: parent.height - 1
            width: parent.width
            height: 1
            color: You.outlineVariant
        }
    }
}
