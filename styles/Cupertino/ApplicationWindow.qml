import QtQuick
import QtQuick.Templates as T

T.ApplicationWindow {
    flags: Qt.Window | Qt.ExpandedClientAreaHint | Qt.NoTitleBarBackgroundHint
    color: palette.window
    font.pixelSize: 17
    palette {
        window: Ios.page
        windowText: Ios.label
        base: Ios.card
        alternateBase: Ios.dark ? "#262629" : "#e9e9eb"
        text: Ios.label
        placeholderText: Ios.tertiary
        button: Ios.accent
        buttonText: Ios.label
        highlight: Ios.accent
        highlightedText: "#ffffff"
        link: Ios.accent
        mid: Ios.line
        toolTipText: Ios.label
    }
}
