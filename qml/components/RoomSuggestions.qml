pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// under a room list: built-in rooms not joined yet, and the way to the search
ColumnLayout {
    id: view
    required property var finder           // Rooms.finder or Chat.finder
    signal joinRequested(string link)
    signal joinAsRequested(string link, string title)
    signal searchRequested()

    // the built-in ones come first in the list
    readonly property var open: {
        const list = []
        for (let i = 0; view.finder && i < view.finder.rooms.count; ++i) {
            const r = view.finder.rooms.get(i)
            if (view.finder.rooms.revision >= 0 && r.official === true && !r.member)
                list.push(r)
        }
        return list
    }

    spacing: 0

    Label {
        visible: view.open.length > 0
        text: qsTr("Rooms to join")
        font.bold: true
        opacity: 0.7
        Layout.margins: 12
        Layout.bottomMargin: 4
    }
    Repeater {
        model: view.open
        delegate: ItemDelegate {
            id: entry
            required property var modelData
            Layout.fillWidth: true
            contentItem: RowLayout {
                ColumnLayout {
                    spacing: 2
                    Layout.fillWidth: true
                    Label {
                        text: entry.modelData.title
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Label {
                        text: entry.modelData.about || ""
                        textFormat: Text.PlainText
                        opacity: 0.7
                        font.pixelSize: 12
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }
                Label { text: qsTr("Join"); color: Theme.accent; font.bold: true }
            }
            onClicked: view.joinRequested(entry.modelData.link)
            onPressAndHold: joinMenu.show(entry.modelData, entry)
        }
    }
    RoomJoinMenu {
        id: joinMenu
        onJoinRequested: (link) => view.joinRequested(link)
        onJoinAsRequested: (link, title) => view.joinAsRequested(link, title)
    }
    Button {
        text: qsTr("Search Rooms...")
        flat: true
        Layout.alignment: Qt.AlignHCenter
        Layout.margins: 8
        onClicked: view.searchRequested()
    }
}
