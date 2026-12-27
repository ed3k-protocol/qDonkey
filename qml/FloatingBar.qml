pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects
import QtQuick.Controls
import QtQuick.Controls.impl
import Cupertino

// iOS 26 tab bar: a floating capsule, and the search as a round button next to it
Item {
    id: bar
    required property var tabs            // [{icon, text, badge}]
    required property int currentIndex
    required property int searchIndex
    /// drawn blurred behind the glass
    property Item behind: null
    signal chosen(int index)

    implicitHeight: 62

    // the page under a surface, blurred
    component Glass: Item {
        id: glass
        readonly property bool blurred: bar.behind !== null && bar.visible
        RectangularShadow {
            anchors.fill: parent
            radius: height / 2
            blur: 32
            offset.y: 4
            color: Ios.shadow
        }
        ShaderEffectSource {
            id: page
            // the bar fills its loader, which stands next to the pages
            anchors.fill: parent
            visible: false
            sourceItem: glass.blurred ? bar.behind : null
            sourceRect: Qt.rect(bar.parent.x + glass.x, bar.parent.y + glass.y, glass.width, glass.height)
        }
        Rectangle {
            id: shape
            anchors.fill: parent
            radius: height / 2
            visible: false
            layer.enabled: true
        }
        MultiEffect {
            anchors.fill: parent
            visible: glass.blurred
            source: page
            autoPaddingEnabled: false
            blurEnabled: true
            blur: 1
            blurMax: 24
            maskEnabled: true
            maskSource: shape
        }
        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: Ios.dark ? "#c71c1c1e" : "#c7ffffff"
            border.width: 0.5
            border.color: Ios.glassEdge
        }
    }

    component Badge: Rectangle {
        property int count: 0
        visible: count > 0
        implicitWidth: Math.max(18, number.implicitWidth + 9)
        implicitHeight: 18
        radius: 9
        color: "#ff383c"
        Text {
            id: number
            anchors.centerIn: parent
            text: parent.count > 99 ? "99+" : parent.count
            color: "white"
            font.pixelSize: 12
            font.weight: Font.Medium
        }
    }

    Glass { id: capsule; width: parent.width - height - 10; height: parent.height }
    Glass { id: round; x: parent.width - width; width: height; height: parent.height }

    Row {
        id: row
        x: 4
        y: 4
        height: bar.height - 8
        readonly property real cell: (capsule.width - 8) / Math.max(1, bar.tabs.length - 1)

        Repeater {
            model: bar.tabs
            AbstractButton {
                id: tab
                required property var modelData
                required property int index
                readonly property bool on: index === bar.currentIndex
                visible: index !== bar.searchIndex
                width: row.cell
                height: row.height
                text: modelData.text
                Accessible.role: Accessible.PageTab
                Accessible.name: modelData.badge > 0 ? text + ", " + modelData.badge : text
                onClicked: bar.chosen(index)
                background: Rectangle {
                    radius: height / 2
                    color: tab.on ? (Ios.dark ? "#33ffffff" : "#17000000") : "transparent"
                }
                contentItem: Item {
                    IconImage {
                        id: symbol
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 6
                        width: 26
                        height: 26
                        sourceSize: Qt.size(26, 26)
                        source: "image://icons/" + tab.modelData.icon + (tab.on ? ".on" : "")
                        color: Ios.label
                    }
                    Text {
                        y: 34
                        width: parent.width
                        text: tab.text
                        font.pixelSize: 11
                        font.weight: tab.on ? Font.DemiBold : Font.Medium
                        // long words of some languages shrink instead of being cut off
                        fontSizeMode: Text.HorizontalFit
                        minimumPixelSize: 7
                        horizontalAlignment: Text.AlignHCenter
                        color: Ios.label
                    }
                    Badge {
                        x: symbol.x + symbol.width - 6
                        y: 3
                        count: tab.modelData.badge
                    }
                }
            }
        }
    }

    AbstractButton {
        id: search
        readonly property var tab: bar.tabs[bar.searchIndex]
        anchors.fill: round
        text: tab.text
        Accessible.role: Accessible.PageTab
        onClicked: bar.chosen(bar.searchIndex)
        background: Item {
            Rectangle {
                anchors.fill: parent
                anchors.margins: 4
                radius: height / 2
                color: bar.currentIndex === bar.searchIndex ? (Ios.dark ? "#33ffffff" : "#17000000") : "transparent"
            }
        }
        contentItem: Item {
            IconImage {
                anchors.centerIn: parent
                width: 26
                height: 26
                sourceSize: Qt.size(26, 26)
                source: "image://icons/" + search.tab.icon
                color: Ios.label
            }
        }
    }
}
