import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// what an archive holds; greyed: its data is not here yet
Page {
    id: page
    property string fileId
    property string fileName

    Component.onCompleted: Archive.show(fileId, fileName)
    Component.onDestruction: Archive.show("", "")
    Binding { target: Archive; property: "active"; value: page.visible && Core.connected }

    header: ToolBar {
        RowLayout {
            anchors.fill: parent
            ToolButton { text: "‹"; font.pixelSize: 22; onClicked: page.StackView.view.pop() }
            Label { textFormat: Text.PlainText; text: page.fileName; elide: Text.ElideMiddle; Layout.fillWidth: true }
            BusyIndicator { running: Archive.busy; visible: running; Layout.preferredHeight: 28; Layout.preferredWidth: 28 }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        Label {
            textFormat: Text.PlainText
            text: Archive.status + (Archive.format.length > 0 ? "  ·  " + Archive.format : "")
                  + (Archive.fileCount > 0 ? "  ·  " + qsTr("%n file(s)", "", Archive.fileCount) : "")
            padding: 8
            opacity: 0.7
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
        ListView {
            id: list
            clip: true
            model: Archive.files
            Layout.fillWidth: true
            Layout.fillHeight: true
            delegate: ItemDelegate {
                required property var row
                width: list.width
                opacity: row.here ? 1 : 0.5
                contentItem: ColumnLayout {
                    spacing: 2
                    Label { textFormat: Text.PlainText; text: row.name; elide: Text.ElideMiddle; Layout.fillWidth: true }
                    Label {
                        visible: !row.directory
                        text: Fmt.size(row.size)
                        opacity: 0.7
                        font.pixelSize: 12
                    }
                }
            }
            ListLoading {
                visible: list.count === 0 && !Archive.files.loaded
                text: qsTr("Loading contents...")
            }
            ScrollIndicator.vertical: ScrollIndicator {}
        }
    }
}
