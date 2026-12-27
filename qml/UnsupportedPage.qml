import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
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

    header: PageHeader {
        back: true
        title: page.fileName
        titleElide: Text.ElideMiddle
        onBackClicked: page.StackView.view.pop()
    }

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - 40, 420)
        spacing: 12
        IconImage {
            source: Theme.icon("file")
            sourceSize: Qt.size(64, 64)
            color: Theme.secondary
            Layout.preferredWidth: 64
            Layout.preferredHeight: 64
            Layout.alignment: Qt.AlignHCenter
        }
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
