import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// find in an open chat: the page's "Find..." or Ctrl/Cmd+F. Starts at the newest message with the
// text and goes back in time from there (Return, or the up arrow)
RowLayout {
    id: bar
    required property var rows   // RowModel
    required property ListView view
    property bool active: false
    property alias field: input
    readonly property string needle: active ? input.text.trim() : ""
    property var keys: []         // posts with the text, oldest first
    property string currentKey

    function open() {
        active = true
        input.forceActiveFocus()
        input.selectAll()
        restart()
    }
    function close() {
        active = false
        keys = []
        currentKey = ""
        input.focus = false
        Display.hideKeyboard()
    }
    function step(delta) {
        if (keys.length === 0)
            return
        currentKey = keys[(keys.indexOf(currentKey) + delta + keys.length) % keys.length]
        reveal()
    }
    // another text: from the newest again
    function restart() {
        currentKey = ""
        refresh()
        reveal()
    }
    // messages came or went: the current one stays
    function refresh() {
        if (!active)
            return
        const found = rows.keysWithText(needle)
        keys = found
        if (!found.includes(currentKey))
            currentKey = found.length > 0 ? found[found.length - 1] : ""
    }
    function reveal() {
        const at = currentKey === "" ? -1 : rows.indexOf(currentKey)
        if (at >= 0)
            view.positionViewAtIndex(at, ListView.Center)
    }

    visible: active
    spacing: 4
    onNeedleChanged: if (active) restart()

    Connections {
        target: bar.rows
        enabled: bar.active
        function onCountChanged() { Qt.callLater(bar.refresh) }
    }
    Shortcut {
        sequences: [StandardKey.Find]
        enabled: bar.view.visible
        onActivated: bar.open()
    }
    Shortcut {
        sequences: [StandardKey.FindNext]
        enabled: bar.active && bar.view.visible
        onActivated: bar.step(-1)
    }
    Shortcut {
        sequences: [StandardKey.FindPrevious]
        enabled: bar.active && bar.view.visible
        onActivated: bar.step(1)
    }
    Shortcut {
        sequence: "Escape"
        enabled: bar.active && bar.view.visible
        onActivated: bar.close()
    }

    SearchField {
        id: input
        placeholderText: qsTr("Find in chat")
        Layout.fillWidth: true
        Layout.leftMargin: 8
        Keys.onReturnPressed: (event) => bar.step(event.modifiers & Qt.ShiftModifier ? 1 : -1)
        Keys.onEnterPressed: (event) => bar.step(event.modifiers & Qt.ShiftModifier ? 1 : -1)
        // Android's back key: the bar first, not the page
        Keys.onBackPressed: bar.close()
    }
    Label {
        visible: text.length > 0
        text: bar.needle === "" ? ""
              : bar.keys.length === 0 ? qsTr("No matches")
              : qsTr("%1 of %2").arg(bar.keys.indexOf(bar.currentKey) + 1).arg(bar.keys.length)
        font.pixelSize: 12
        color: Theme.secondary
    }
    RoundAction {
        text: qsTr("Older match")
        icon.source: Theme.icon("up")
        size: 40
        enabled: bar.keys.length > 0
        onClicked: bar.step(-1)
    }
    RoundAction {
        text: qsTr("Newer match")
        icon.source: Theme.icon("down")
        size: 40
        enabled: bar.keys.length > 0
        onClicked: bar.step(1)
    }
    RoundAction {
        text: qsTr("Close")
        icon.source: Theme.icon("close")
        size: 40
        Layout.rightMargin: 8
        onClicked: bar.close()
    }
}
