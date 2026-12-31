import QtQuick
import QtQuick.Controls
import qDonkey

// long press on a room not joined yet
Menu {
    id: menu
    property var row: ({})
    signal joinRequested(string link)
    signal joinAsRequested(string link, string title)

    function show(row) {
        menu.row = row
        menu.popup()
    }

    MenuItem { text: qsTr("Join"); onTriggered: menu.joinRequested(menu.row.link) }
    MenuItem { text: qsTr("Join with Name..."); onTriggered: menu.joinAsRequested(menu.row.link, menu.row.title || "") }
}
