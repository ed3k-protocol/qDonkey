pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// takes room identities (an ed3k:member link, or those of a pair code): asks which, warns
// before one replaces another
Item {
    id: root
    signal imported()
    property var found: []
    property var picked: []

    // no link yet: scan or paste one
    function ask() {
        field.clear()
        error.visible = false
        source.open()
    }
    /// false: no identity in it
    function offer(text) {
        const list = Chat.readIdentities(text)
        if (list.length === 0)
            return false
        found = list
        // one that replaces the identity here only when chosen
        picked = list.map(i => i.state === "new" || i.state === "nick")
        choice.open()
        return true
    }

    Dialog {
        id: source
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent ? parent.width - 32 : 400, 420)
        modal: true
        title: qsTr("Import Identity")
        standardButtons: Dialog.Ok | Dialog.Cancel
        contentItem: ColumnLayout {
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Scan or paste the identity exported on the computer (IRC, Rooms, Export identity) or on another phone.")
            }
            InputField {
                id: field
                placeholderText: "ed3k:member?..."
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                Layout.fillWidth: true
            }
            RowLayout {
                Button { text: qsTr("Scan..."); onClicked: { source.close(); scan.open() } }
                Button { text: qsTr("Paste"); onClicked: { field.clear(); field.paste() } }
            }
            Label { id: error; visible: false; color: Theme.error; text: qsTr("Not a room identity."); Layout.fillWidth: true }
        }
        onAccepted: {
            if (!root.offer(field.text)) {
                error.visible = true
                open()
            }
        }
    }

    ScanPopup {
        id: scan
        hint: qsTr("Point the camera at the identity code")
        onScanned: (text) => {
            if (!root.offer(text)) {
                field.clear()
                error.visible = true
                source.open()
            }
        }
    }

    Dialog {
        id: choice
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent ? parent.width - 32 : 400, 420)
        modal: true
        title: qsTr("Import room identities?")
        standardButtons: Dialog.Ok | Dialog.Cancel
        contentItem: ColumnLayout {
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("In Chat Only this phone then is the same member of these rooms:")
            }
            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(contentHeight, 280)
                clip: true
                model: root.found
                delegate: CheckDelegate {
                    id: item
                    required property int index
                    required property var modelData
                    width: ListView.view.width
                    text: modelData.title   // screen readers; without it the box sits in the middle
                    enabled: modelData.state !== "same"
                    checked: root.picked[index] === true
                    onToggled: { const p = root.picked.slice(); p[index] = checked; root.picked = p }
                    contentItem: ColumnLayout {
                        spacing: 0
                        // titles and nicks: never markup
                        Label { text: (item.modelData.private ? "🔑 " : "") + item.modelData.title; textFormat: Text.PlainText; elide: Text.ElideRight; Layout.fillWidth: true }
                        Label {
                            textFormat: Text.PlainText
                            font.pixelSize: 12
                            opacity: 0.8
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                            Layout.rightMargin: 36
                            color: item.modelData.state === "other" ? Theme.error : palette.text
                            text: item.modelData.state === "same" ? qsTr("already on this phone")
                                : item.modelData.state === "other" ? qsTr("replaces the identity this phone has there")
                                : item.modelData.state === "nick" ? qsTr("already on this phone, sets your nick to %1").arg(item.modelData.nick)
                                : item.modelData.nick
                        }
                    }
                }
            }
        }
        onAccepted: {
            const codes = root.found.filter((f, i) => root.picked[i]).map(f => f.code)
            root.found = []
            if (codes.length === 0)
                return
            Chat.importIdentities(codes)
            root.imported()
        }
        onRejected: root.found = []
    }
}
