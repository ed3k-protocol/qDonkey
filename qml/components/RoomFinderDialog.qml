pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// find ed3k rooms by words of their title (listed rooms in Kad), friends' rooms, the built-in ones
Dialog {
    id: dialog
    required property var finder           // Rooms.finder or Chat.finder
    signal joinRequested(string link)
    signal joinAsRequested(string link, string title)
    signal openRequested(string room)

    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    title: qsTr("Search Rooms")
    standardButtons: Dialog.Close
    width: Math.min((parent ? parent.width : 360) - 24, 560)
    height: (parent ? parent.height : 640) * 0.8
    onAboutToShow: finder.refresh()

    contentItem: ColumnLayout {
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            InputField {
                id: words
                placeholderText: qsTr("Words of the room title")
                inputMethodHints: Qt.ImhNoPredictiveText
                Layout.fillWidth: true
                onAccepted: dialog.finder.search(text)
            }
            Button {
                text: qsTr("Search")
                highlighted: true
                enabled: words.text.trim().length > 0 && !dialog.finder.searching
                onClicked: { Qt.inputMethod.hide(); dialog.finder.search(words.text) }
            }
        }
        Button {
            visible: dialog.finder.hasFriends
            flat: true
            text: qsTr("Ask Friends for Their Rooms")
            enabled: !dialog.finder.searching
            onClicked: dialog.finder.askFriends()
        }
        RowLayout {
            visible: dialog.finder.status.length > 0
            Layout.fillWidth: true
            BusyIndicator {
                visible: dialog.finder.searching
                running: visible
                Layout.preferredWidth: 24
                Layout.preferredHeight: 24
            }
            Label {
                text: dialog.finder.status
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                opacity: 0.7
                Layout.fillWidth: true
            }
        }
        ListView {
            id: list
            clip: true
            model: dialog.finder.rooms
            Layout.fillWidth: true
            Layout.fillHeight: true
            delegate: ItemDelegate {
                id: entry
                required property var row
                width: list.width
                contentItem: RowLayout {
                    ColumnLayout {
                        spacing: 2
                        Layout.fillWidth: true
                        Label {
                            text: entry.row.title || qsTr("(no title)")
                            textFormat: Text.PlainText
                            font.bold: entry.row.official === true
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Label {
                            visible: text.length > 0
                            text: entry.row.about || ""
                            textFormat: Text.PlainText
                            opacity: 0.7
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Label {
                            visible: text.length > 0
                            text: {
                                const kind = []
                                if (entry.row.official)
                                    kind.push(qsTr("official"))
                                if (entry.row.moderated)
                                    kind.push(qsTr("moderated"))
                                if (entry.row.media)
                                    kind.push(qsTr("pictures and videos"))
                                if ((entry.row.friends || []).length > 0)
                                    kind.push(qsTr("from %1").arg(entry.row.friends.join(", ")))
                                return kind.join("  ·  ")
                            }
                            textFormat: Text.PlainText
                            opacity: 0.6
                            font.pixelSize: 11
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                    Label {
                        text: entry.row.member ? qsTr("Open") : qsTr("Join")
                        color: Theme.accent
                        font.bold: true
                    }
                }
                onClicked: {
                    dialog.close()
                    if (entry.row.member)
                        dialog.openRequested(dialog.finder.heldRoom(entry.row.key))
                    else
                        dialog.joinRequested(entry.row.link)
                }
                onPressAndHold: if (!entry.row.member) joinMenu.show(entry.row, entry)
            }
            RoomJoinMenu {
                id: joinMenu
                onJoinRequested: (link) => { dialog.close(); dialog.joinRequested(link) }
                onJoinAsRequested: (link, title) => { dialog.close(); dialog.joinAsRequested(link, title) }
            }
            ScrollIndicator.vertical: ScrollIndicator {}
        }
    }
}
