pragma Singleton
import QtQuick

// iOS 26 system colours
QtObject {
    readonly property bool dark: Application.styleHints.colorScheme === Qt.Dark
    readonly property color accent: dark ? "#0091ff" : "#0088ff"
    readonly property color label: dark ? "#ffffff" : "#000000"
    readonly property color secondary: dark ? "#99ebebf5" : "#993c3c43"
    readonly property color tertiary: dark ? "#4debebf5" : "#4d3c3c43"
    readonly property color page: dark ? "#000000" : "#ffffff"
    readonly property color card: dark ? "#1c1c1e" : "#ffffff"
    readonly property color sheet: dark ? "#1c1c1e" : "#f8f8fa"
    readonly property color fill: dark ? "#3d767680" : "#1f787880"
    readonly property color pressed: dark ? "#5c767680" : "#33787880"
    readonly property color line: dark ? "#66545458" : "#333c3c43"
    readonly property color green: dark ? "#30d158" : "#34c759"
    // stands in for Liquid Glass
    readonly property color glass: dark ? "#f02c2c2e" : "#f5ffffff"
    readonly property color glassEdge: dark ? "#33ffffff" : "#14000000"
    readonly property color shadow: dark ? "#80000000" : "#29000000"
    readonly property color dim: dark ? "#7a000000" : "#33000000"
}
