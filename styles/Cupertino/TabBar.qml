import QtQuick
import QtQuick.Templates as T

// segmented control
T.TabBar {
    id: control
    implicitWidth: implicitContentWidth + leftPadding + rightPadding
    implicitHeight: 36
    padding: 2
    spacing: 0
    contentItem: ListView {
        model: control.contentModel
        currentIndex: control.currentIndex
        spacing: control.spacing
        orientation: ListView.Horizontal
        interactive: false
        highlightMoveDuration: 200
        highlightResizeDuration: 0
        highlight: Rectangle {
            radius: height / 2
            color: Ios.dark ? "#636366" : "#ffffff"
            border.width: 0.5
            border.color: Ios.glassEdge
        }
    }
    background: Rectangle {
        radius: height / 2
        color: Ios.fill
    }
}
