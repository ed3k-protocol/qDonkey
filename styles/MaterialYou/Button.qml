import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls.impl
import QtQuick.Controls.Material
import QtQuick.Controls.Material.impl

// filled tonal; highlighted: filled, flat: text button
T.Button {
    id: control
    readonly property color tint: highlighted ? You.primaryText : flat ? You.primary : You.secondaryContainerText

    implicitWidth: Math.max(implicitBackgroundWidth, implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset, implicitContentHeight + topPadding + bottomPadding)
    topInset: 4
    bottomInset: 4
    horizontalPadding: flat ? 12 : 24
    verticalPadding: 12
    spacing: 8
    font.pixelSize: 14
    font.weight: Font.Medium
    icon.width: 20
    icon.height: 20
    contentItem: IconLabel {
        spacing: control.spacing
        mirrored: control.mirrored
        display: control.display
        icon: control.icon
        defaultIconColor: control.enabled ? control.tint : You.surfaceText
        text: control.text
        font: control.font
        color: control.enabled ? control.tint : You.surfaceText
        opacity: control.enabled ? 1 : 0.38
    }
    background: Rectangle {
        implicitWidth: 48
        implicitHeight: 40
        radius: height / 2
        color: control.flat ? "transparent"
             : !control.enabled ? Qt.alpha(You.surfaceText, 0.12)
             : control.highlighted ? You.primary : You.secondaryContainer
        Ripple {
            anchors.fill: parent
            clip: true
            clipRadius: parent.radius
            pressed: control.pressed
            anchor: control
            active: control.enabled && (control.down || control.visualFocus || control.hovered)
            color: control.Material.rippleColor
        }
    }
}
