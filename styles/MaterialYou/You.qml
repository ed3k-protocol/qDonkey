pragma Singleton
import QtQuick

// Material 3 colour roles, blue seed. Their "on surface" is surfaceText here: QML takes
// onSurface for a signal handler
QtObject {
    readonly property bool dark: Application.styleHints.colorScheme === Qt.Dark
    readonly property color primary: dark ? "#a8c7fa" : "#0b57d0"
    readonly property color primaryText: dark ? "#062e6f" : "#ffffff"
    readonly property color secondaryContainer: dark ? "#004a77" : "#c2e7ff"
    readonly property color secondaryContainerText: dark ? "#c2e7ff" : "#001d35"
    readonly property color surface: dark ? "#131314" : "#ffffff"
    readonly property color surfaceContainer: dark ? "#1e1f20" : "#f0f4f9"
    readonly property color surfaceContainerHigh: dark ? "#282a2c" : "#e9eef6"
    readonly property color surfaceText: dark ? "#e3e3e3" : "#1f1f1f"
    readonly property color surfaceVariantText: dark ? "#c4c7c5" : "#444746"
    readonly property color outline: dark ? "#8e918f" : "#747775"
    readonly property color outlineVariant: dark ? "#444746" : "#c4c7c5"
}
