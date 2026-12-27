pragma Singleton
import QtQuick
import qDonkey

// what the pages need to know about the phone's look; the controls have theirs in styles/
QtObject {
    readonly property bool ios: Phone.ios
    readonly property bool dark: Application.styleHints.colorScheme === Qt.Dark
    readonly property color page: ios ? (dark ? "#000000" : "#ffffff") : (dark ? "#131314" : "#ffffff")
    /// page behind cards (settings)
    readonly property color grouped: ios ? (dark ? "#000000" : "#f2f2f7") : (dark ? "#131314" : "#f0f4f9")
    readonly property color accent: ios ? (dark ? "#0091ff" : "#0088ff") : (dark ? "#a8c7fa" : "#0b57d0")
    readonly property color accentText: ios || !dark ? "#ffffff" : "#062e6f"
    readonly property color field: ios ? (dark ? "#3d767680" : "#1f787880") : (dark ? "#282a2c" : "#e9eef6")
    readonly property color secondary: ios ? (dark ? "#99ebebf5" : "#993c3c43") : (dark ? "#c4c7c5" : "#444746")
    readonly property color line: ios ? (dark ? "#66545458" : "#333c3c43") : (dark ? "#444746" : "#c4c7c5")
    readonly property color error: ios ? (dark ? "#ff4245" : "#ff383c") : (dark ? "#f2b8b5" : "#b3261e")
    // chat
    readonly property color myBubble: ios ? accent : (dark ? "#004a77" : "#d3e3fd")
    readonly property color myText: ios ? "#ffffff" : (dark ? "#c2e7ff" : "#041e49")
    readonly property color bubble: ios ? (dark ? "#262629" : "#e9e9eb") : (dark ? "#282a2c" : "#e9eef6")
    readonly property color text: ios ? (dark ? "#ffffff" : "#000000") : (dark ? "#e3e3e3" : "#1f1f1f")
    readonly property int bubbleRadius: ios ? 18 : 20
    /// iOS: the bottom bar floats over a tab's first page, which keeps this much free (Main)
    property real barSpace: 0

    function icon(name) { return "image://icons/" + name }
}
