import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// a file with no viewer in the app
Page {
    id: page
    property string fileId                // of the core, or
    property url source                   // a local file
    property string fileName
    property real fileSize: 0

    title: fileName

    header: ToolBar {
        RowLayout {
            anchors.fill: parent
            ToolButton { text: "‹"; font.pixelSize: 22; onClicked: page.StackView.view.pop() }
            Label { textFormat: Text.PlainText; text: page.fileName; elide: Text.ElideMiddle; Layout.fillWidth: true }
        }
    }

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - 40, 420)
        spacing: 12
        Label { text: "📄"; font.pixelSize: 64; Layout.alignment: Qt.AlignHCenter }
        Label {
            text: page.fileName
            textFormat: Text.PlainText
            font.bold: true
            wrapMode: Text.WrapAnywhere
            horizontalAlignment: Text.AlignHCenter
            Layout.fillWidth: true
        }
        OpenElsewhere {
            fileId: page.fileId
            source: page.source
            fileName: page.fileName
            fileSize: page.fileSize
            Layout.fillWidth: true
        }
    }
}
