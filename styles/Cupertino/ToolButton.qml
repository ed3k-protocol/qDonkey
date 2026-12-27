import QtQuick
import QtQuick.Templates as T

// round glass button with a black symbol; with a text a capsule
T.ToolButton {
    id: control
    readonly property color tint: checked ? Ios.accent : Ios.label

    implicitWidth: Math.max(implicitBackgroundWidth, implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: implicitBackgroundHeight
    horizontalPadding: text.length > 0 ? 14 : 0
    verticalPadding: 0
    spacing: 6
    font.pixelSize: 17
    font.weight: Font.Medium
    icon.width: 22
    icon.height: 22

    contentItem: SymbolLabel {
        button: control
        color: control.tint
        opacity: control.enabled ? 1 : 0.3
    }
    background: GlassPanel {
        implicitWidth: 44
        implicitHeight: 44
        scale: control.down ? 1.08 : 1
        Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }
    }
}
