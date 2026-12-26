import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// centred in a list whose rows the core has not sent yet: EmptyState only once it said "none"
ColumnLayout {
    property alias text: label.text
    anchors.centerIn: parent
    width: parent ? parent.width - 48 : 300
    spacing: 10
    BusyIndicator { running: parent.visible; Layout.alignment: Qt.AlignHCenter }
    Label {
        id: label
        textFormat: Text.PlainText
        opacity: 0.7
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        Layout.fillWidth: true
    }
}
