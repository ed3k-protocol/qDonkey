import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// ed3k keyword search through the core's node
Page {
    id: page

    Binding { target: Search; property: "active"; value: page.visible && Core.connected }

    header: ToolBar {
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            TextField {
                id: query
                placeholderText: liveBox.checked ? qsTr("Search live channels") : qsTr("Search ed3k")
                inputMethodHints: Qt.ImhNoPredictiveText
                // Android: default is "Next" (Tab to the button) when another control can take focus
                EnterKey.type: Qt.EnterKeySearch
                Layout.fillWidth: true
                onAccepted: { Search.start(text, liveBox.checked); focus = false }
            }
            ToolButton {
                text: Search.running ? "■" : "🔍"
                onClicked: Search.running ? Search.stop() : Search.start(query.text, liveBox.checked)
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 12
            Layout.rightMargin: 12
            CheckBox { id: liveBox; text: qsTr("Live channels") }
            Item { Layout.fillWidth: true }
            BusyIndicator { running: Search.running; visible: running; Layout.preferredHeight: 28; Layout.preferredWidth: 28 }
            Label { textFormat: Text.PlainText; text: Search.stateText; opacity: 0.7 }
        }

        ListView {
            id: list
            clip: true
            model: Search.results
            Layout.fillWidth: true
            Layout.fillHeight: true
            delegate: ItemDelegate {
                required property var row
                required property int index
                width: list.width
                // verdict 1 fake, 2 harmful, 3 spam (filter-list.md)
                readonly property bool flagged: row.ed3kVerdict > 0 && row.ed3kVerdict < 4 || row.isSpam
                opacity: row.ed3kHidden ? 0.4 : 1
                contentItem: ColumnLayout {
                    spacing: 2
                    Label {
                        text: row.fileName
                        textFormat: Text.PlainText
                        elide: Text.ElideMiddle
                        color: flagged ? "tomato" : palette.text
                        Layout.fillWidth: true
                    }
                    Label {
                        // knownType: 1 shared, 2 downloading, 3 downloaded before (SearchFile::KnownType)
                        text: Fmt.size(row.fileSize) + "  ·  " + qsTr("%1 sources").arg(row.sourceCount)
                              + (row.knownType === 1 ? "  ·  " + qsTr("shared") :
                                 row.knownType === 2 ? "  ·  " + qsTr("downloading") : "")
                        opacity: 0.7
                        font.pixelSize: 12
                    }
                }
                onClicked: confirm.ask(index, row.fileName, row.fileSize, flagged)
            }
            EmptyState {
                visible: list.count === 0
                title: Search.lastQuery.length > 0 && !Search.running ? qsTr("Nothing found") : qsTr("Search the ed3k network")
                hint: Search.error
            }
            ScrollIndicator.vertical: ScrollIndicator {}
        }
    }

    Dialog {
        id: confirm
        property int index: -1
        property bool flagged: false
        function ask(i, name, size, isFlagged) {
            index = i
            flagged = isFlagged
            info.text = name + "\n" + Fmt.size(size)
            open()
        }
        anchors.centerIn: parent
        title: qsTr("Download?")
        standardButtons: Dialog.Yes | Dialog.No
        width: Math.min(page.width - 32, 420)
        ColumnLayout {
            anchors.fill: parent
            Label { id: info; textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere; Layout.fillWidth: true }
            Label {
                visible: confirm.flagged
                text: qsTr("A filter list marks this file as fake or harmful.")
                color: "tomato"
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
        }
        onAccepted: Search.download(index)
    }
}
