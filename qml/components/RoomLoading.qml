import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// a room joined just now: its name, members and posts come from other members, who have to be
// found first. Large in the empty page, a line below posts that came already
GridLayout {
    id: view
    property bool large: true
    property string text: qsTr("Loading room data...")
    property string hint: qsTr("Looking for members of this room. The first time this can take a few minutes.")

    columns: large ? 1 : 2
    rowSpacing: 10
    columnSpacing: 8

    BusyIndicator {
        running: view.visible
        Layout.preferredWidth: view.large ? 48 : 22
        Layout.preferredHeight: view.large ? 48 : 22
        Layout.alignment: Qt.AlignCenter
    }
    Label {
        text: view.text
        font.pixelSize: view.large ? 17 : 13
        horizontalAlignment: view.large ? Text.AlignHCenter : Text.AlignLeft
        wrapMode: Text.WordWrap
        Layout.fillWidth: true
    }
    Label {
        visible: view.large
        text: view.hint
        textFormat: Text.PlainText
        opacity: 0.7
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        Layout.fillWidth: true
    }
}
