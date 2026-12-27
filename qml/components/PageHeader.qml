import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// title line of a page. A tab's first page: large title on iOS; a page on top of it: back button
// and a small one. Children are the buttons on the right, `below` what stands under the line
ToolBar {
    id: header
    property string title
    property string subtitle
    property bool back: false
    property int titleElide: Text.ElideRight
    signal backClicked()
    default property alias actions: actionRow.data
    property alias below: belowColumn.data

    contentItem: ColumnLayout {
        spacing: 0
        RowLayout {
            spacing: Theme.ios ? 10 : 0
            Layout.fillWidth: true
            Layout.leftMargin: header.back ? (Theme.ios ? 12 : 4) : 16
            Layout.rightMargin: Theme.ios ? 12 : 4
            Layout.topMargin: Theme.ios && header.back ? 4 : 0
            Layout.bottomMargin: Theme.ios && header.back ? 6 : 0
            Layout.preferredHeight: Theme.ios ? (header.back ? 44 : 54) : 64
            ToolButton {
                visible: header.back
                icon.source: Theme.icon("back")
                Accessible.name: qsTr("Back")
                onClicked: header.backClicked()
            }
            ColumnLayout {
                spacing: 0
                Layout.fillWidth: true
                Layout.leftMargin: !Theme.ios && header.back ? 4 : 0
                Label {
                    text: header.title
                    textFormat: Text.PlainText
                    elide: header.titleElide
                    font.pixelSize: Theme.ios ? (header.back ? 17 : 34) : (header.back ? 18 : 24)
                    font.weight: Theme.ios ? (header.back ? Font.DemiBold : Font.Bold) : Font.Normal
                    Layout.fillWidth: true
                }
                Label {
                    visible: text.length > 0
                    text: header.subtitle
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    font.pixelSize: 12
                    color: Theme.secondary
                    Layout.fillWidth: true
                }
            }
            RowLayout {
                id: actionRow
                spacing: Theme.ios ? 8 : 0
            }
        }
        ColumnLayout {
            id: belowColumn
            visible: children.length > 0
            spacing: 8
            Layout.fillWidth: true
        }
    }
}
