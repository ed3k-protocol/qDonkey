import QtQuick
import QtQuick.Controls
import qDonkey

// long press on a room not joined yet
Menu {
    id: menu
    property var row: ({})
    signal joinRequested(string link)
    signal joinAsRequested(string link, string title)

    function show(row, item) {
        menu.row = row
        menu.popup(item, 24, item.height / 2)   // a touch has no cursor to open at
    }

    MenuItem { text: qsTr("Join"); onTriggered: menu.joinRequested(menu.row.link) }
    MenuItem { text: qsTr("Join with Name..."); onTriggered: menu.joinAsRequested(menu.row.link, menu.row.title || "") }
}
