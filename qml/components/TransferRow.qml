import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// one transfer: name, progress, speed and a status line
ItemDelegate {
    id: row
    property string name
    property real progress: -1     // < 0: no bar
    property real rate: 0
    property var networks: []      // NetworkIcons keys
    property string status
    property string detail
    property bool dimmed: false

    width: ListView.view ? ListView.view.width : implicitWidth
    opacity: dimmed ? 0.55 : 1

    contentItem: ColumnLayout {
        spacing: 4
        Label {
            text: row.name
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
            font.pixelSize: 15
            Layout.fillWidth: true
        }
        ProgressBar {
            visible: row.progress >= 0
            value: row.progress
            Layout.fillWidth: true
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            NetworkIcons { networks: row.networks }
            Label {
                text: row.status
                textFormat: Text.PlainText
                opacity: 0.75
                font.pixelSize: 12
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
            Label {
                text: row.detail
                textFormat: Text.PlainText
                opacity: 0.75
                font.pixelSize: 12
            }
            Label {
                text: Fmt.speed(row.rate)
                font.pixelSize: 12
                font.bold: true
            }
        }
    }
}
