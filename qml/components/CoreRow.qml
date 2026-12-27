import QtQuick
import QtQuick.Controls
import qDonkey

// a saved core: tap connects, a long press or a swipe either way offers to rename or forget it
SwipeDelegate {
    id: row
    required property string name
    required property string address
    signal connectRequested()
    signal renameRequested()
    signal forgetRequested()

    text: name + "  —  " + address
    leftPadding: 16
    rightPadding: 16
    contentItem: Label {
        text: row.text
        // the name may come from a pair link: never markup
        textFormat: Text.PlainText
        font: row.font
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
        // a tap on an open row only closes it (the delegate itself has no click then)
        MouseArea {
            anchors.fill: parent
            enabled: row.swipe.complete
            onClicked: row.swipe.close()
        }
    }
    // opaque: the actions lie below
    background: Rectangle {
        implicitHeight: 52
        color: Theme.grouped
        Rectangle {
            anchors.fill: parent
            color: Theme.field
            visible: row.down && row.swipe.position === 0
        }
        Rectangle {
            x: row.leftPadding
            y: parent.height - height
            width: parent.width - x
            height: Theme.ios ? 0.5 : 0
            color: Theme.line
        }
    }

    component Action: Label {
        id: action
        property color fill
        signal chosen()
        height: parent.height
        leftPadding: 18
        rightPadding: 18
        font.pixelSize: 15
        verticalAlignment: Text.AlignVCenter
        background: Rectangle {
            color: action.SwipeDelegate.pressed ? Qt.darker(action.fill, 1.2) : action.fill
        }
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.onPressAction: chosen()
        SwipeDelegate.onClicked: { row.swipe.close(); chosen() }
    }
    component Actions: Row {
        id: actions
        property bool forgetLast: false
        height: row.height
        layoutDirection: forgetLast ? Qt.LeftToRight : Qt.RightToLeft
        Action {
            text: qsTr("Rename")
            fill: Theme.accent
            color: Theme.accentText
            onChosen: row.renameRequested()
        }
        Action {
            text: qsTr("Forget")
            fill: Theme.error
            color: Theme.ios || !Theme.dark ? "#ffffff" : "#601410"
            onChosen: row.forgetRequested()
        }
    }
    // Forget stays at the edge
    swipe.left: Actions { anchors.left: parent.left }
    swipe.right: Actions { anchors.right: parent.right; forgetLast: true }

    onClicked: if (swipe.position === 0) connectRequested()
    onPressAndHold: {
        if (swipe.position !== 0)
            return
        // not popup() alone: that takes the mouse position, a phone has none
        const p = mapToItem(Overlay.overlay, width / 3, height / 2)
        menu.popup(Overlay.overlay, p.x, p.y)
    }

    Menu {
        id: menu
        MenuItem { text: qsTr("Rename..."); onTriggered: row.renameRequested() }
        MenuItem { text: qsTr("Forget..."); onTriggered: row.forgetRequested() }
    }
}
