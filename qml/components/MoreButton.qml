import QtQuick
import QtQuick.Controls
import qDonkey

// the ⋮ / ••• button; its children are the menu's items
ToolButton {
    id: button
    default property alias items: menu.contentData
    icon.source: Theme.icon("more")
    Accessible.name: qsTr("More")
    onClicked: menu.open()
    Menu {
        id: menu
        x: button.width - width
        y: button.height + 4
    }
}
