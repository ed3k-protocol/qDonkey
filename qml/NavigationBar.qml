pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import MaterialYou

// Material 3 navigation bar
Rectangle {
    id: bar
    required property var tabs            // [{icon, text, badge}]
    required property int currentIndex
    signal chosen(int index)

    implicitHeight: 72 + SafeArea.margins.bottom
    color: You.surfaceContainer

    Row {
        anchors.left: parent.left
        anchors.right: parent.right
        height: 72
        Repeater {
            model: bar.tabs
            AbstractButton {
                id: tab
                required property var modelData
                required property int index
                readonly property bool on: index === bar.currentIndex
                width: bar.width / bar.tabs.length
                height: 72
                text: modelData.text
                Accessible.role: Accessible.PageTab
                Accessible.name: modelData.badge > 0 ? text + ", " + modelData.badge : text
                onClicked: bar.chosen(index)
                contentItem: Item {
                    Rectangle {
                        id: pill
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 10
                        width: tab.on ? 56 : tab.down ? 44 : 32
                        height: 32
                        radius: 16
                        color: tab.on ? You.secondaryContainer : tab.down ? You.surfaceContainerHigh : "transparent"
                        Behavior on width { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
                    }
                    IconImage {
                        id: symbol
                        anchors.centerIn: pill
                        width: 24
                        height: 24
                        sourceSize: Qt.size(24, 24)
                        source: "image://icons/" + tab.modelData.icon + (tab.on ? ".on" : "")
                        color: tab.on ? You.secondaryContainerText : You.surfaceVariantText
                    }
                    Text {
                        x: 2
                        y: 46
                        width: parent.width - 4
                        text: tab.text
                        font.pixelSize: 12
                        font.weight: tab.on ? Font.DemiBold : Font.Medium
                        // long words of some languages shrink instead of being cut off
                        fontSizeMode: Text.HorizontalFit
                        minimumPixelSize: 7
                        horizontalAlignment: Text.AlignHCenter
                        color: tab.on ? You.surfaceText : You.surfaceVariantText
                    }
                    Rectangle {
                        visible: tab.modelData.badge > 0
                        x: symbol.x + symbol.width - 8
                        y: 8
                        width: Math.max(16, number.implicitWidth + 8)
                        height: 16
                        radius: 8
                        color: You.dark ? "#f2b8b5" : "#b3261e"
                        Text {
                            id: number
                            anchors.centerIn: parent
                            text: tab.modelData.badge > 99 ? "99+" : tab.modelData.badge
                            font.pixelSize: 11
                            font.weight: Font.Medium
                            color: You.dark ? "#601410" : "white"
                        }
                    }
                }
            }
        }
    }
}
