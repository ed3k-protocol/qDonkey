import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls.impl

// capsule; highlighted: the main action, flat: text alone
T.Button {
    id: control
    property bool prominent: highlighted
    readonly property color tint: prominent ? "#ffffff" : flat ? Ios.accent : Ios.label

    implicitWidth: Math.max(implicitBackgroundWidth, implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight, implicitContentHeight + topPadding + bottomPadding)
    horizontalPadding: flat ? 10 : 18
    verticalPadding: 8
    spacing: 6
    font.pixelSize: 17
    font.weight: Font.Medium
    icon.width: 20
    icon.height: 20
    opacity: enabled ? 1 : 0.35

    contentItem: IconLabel {
        spacing: control.spacing
        mirrored: control.mirrored
        display: control.display
        icon: control.icon
        defaultIconColor: control.tint
        text: control.text
        font: control.font
        color: control.tint
    }
    background: Rectangle {
        implicitWidth: 44
        implicitHeight: 44
        radius: height / 2
        color: control.prominent ? (control.down ? Qt.darker(Ios.accent, 1.15) : Ios.accent)
             : control.flat ? (control.down ? Ios.fill : "transparent")
                            : (control.down ? Ios.pressed : Ios.fill)
    }
}
