import QtQuick
import QtQuick.Effects

// floating surface of buttons, menus and dialogs
Item {
    id: panel
    property real radius: height / 2
    property color color: Ios.glass
    property real blur: 16
    RectangularShadow {
        anchors.fill: face
        radius: panel.radius
        blur: panel.blur
        offset.y: panel.blur / 6
        color: Ios.shadow
    }
    Rectangle {
        id: face
        anchors.fill: parent
        radius: Math.min(panel.radius, height / 2)
        color: panel.color
        border.width: 0.5
        border.color: Ios.glassEdge
    }
}
