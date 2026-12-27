import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls.Material

T.ApplicationWindow {
    // edge to edge: the pages go on under the system's bars
    flags: Qt.Window | Qt.ExpandedClientAreaHint | Qt.NoTitleBarBackgroundHint
    color: You.surface
    font.pixelSize: 16
    Material.theme: Material.System
    Material.primary: You.primary
    Material.accent: You.primary
    Material.background: You.surface
    Material.foreground: You.surfaceText
    palette {
        window: You.surface
        windowText: You.surfaceText
        text: You.surfaceText
        base: You.surface
        alternateBase: You.surfaceContainerHigh
        highlight: You.primary
        highlightedText: You.primaryText
        link: You.primary
    }
}
