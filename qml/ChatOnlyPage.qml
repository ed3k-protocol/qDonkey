import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Chat-only mode: rooms through a public ed3k gateway node, no own core.
// ToDo: build once packmule has the room gateway (ed3k-spec extensions/gateway.md,
// docs/packmule-prompt.md) and QDONKEY_WITH_PACKMULE links packmule-ffi.
Page {
    id: page
    signal closeRequested()

    header: ToolBar {
        RowLayout {
            anchors.fill: parent
            ToolButton { text: "‹"; font.pixelSize: 22; onClicked: page.closeRequested() }
            Label { text: qsTr("Chat Only"); font.bold: true; Layout.fillWidth: true }
        }
    }

    ColumnLayout {
        anchors.centerIn: parent
        width: parent.width - 48
        spacing: 12
        Label {
            text: qsTr("Coming soon")
            font.pixelSize: 22
            Layout.alignment: Qt.AlignHCenter
        }
        Label {
            text: qsTr("Chat in ed3k rooms without a computer at home: the phone keeps its own "
                       + "keys, signs and seals its posts, and a public ed3k gateway node relays "
                       + "them and keeps posts while the phone sleeps.")
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            opacity: 0.8
            Layout.fillWidth: true
        }
    }
}
