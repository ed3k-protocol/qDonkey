import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// a file the app cannot show: says so and hands it to another app of the phone
ColumnLayout {
    id: view
    property string fileId                // of the core, or
    property url source                   // a local file
    property string fileName
    property real fileSize: 0             // 0: not known
    property string reason: qsTr("qDonkey cannot show this file type.")

    spacing: 12
    Label {
        text: view.reason
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
        horizontalAlignment: Text.AlignHCenter
        Layout.fillWidth: true
    }
    Button {
        text: qsTr("Open in Another App")
        highlighted: true
        enabled: !Opener.busy
        Layout.alignment: Qt.AlignHCenter
        onClicked: view.fileId.length > 0 ? Opener.saveAndOpen(view.fileId, view.fileName)
                                          : Opener.openLocal(view.source, view.fileName)
    }
    Label {
        visible: view.fileId.length > 0
        text: view.fileSize > 0 ? qsTr("The whole file (%1) is copied to this phone first.").arg(Fmt.size(view.fileSize))
                                : qsTr("The whole file is copied to this phone first.")
        opacity: 0.7
        font.pixelSize: 12
        wrapMode: Text.WordWrap
        horizontalAlignment: Text.AlignHCenter
        Layout.fillWidth: true
    }
}
