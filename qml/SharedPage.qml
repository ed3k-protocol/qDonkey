import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// the core's shared files: filter, then play / view / open
Page {
    id: page
    signal openRequested(string id, string name)
    signal contentsRequested(string id, string name)

    Binding { target: Shared; property: "active"; value: page.visible && Core.connected }

    header: ToolBar {
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            TextField {
                placeholderText: qsTr("Filter %n shared file(s)", "", Shared.total)
                inputMethodHints: Qt.ImhNoPredictiveText
                Layout.fillWidth: true
                EnterKey.type: Qt.EnterKeyDone
                onTextChanged: Shared.filter = text
                onAccepted: focus = false
            }
            BusyIndicator { running: Shared.loading; visible: running; Layout.preferredHeight: 28; Layout.preferredWidth: 28 }
        }
    }

    ListView {
        id: list
        anchors.fill: parent
        clip: true
        model: Shared.files
        delegate: ItemDelegate {
            required property var row
            width: list.width
            contentItem: ColumnLayout {
                spacing: 2
                Label {
                    text: row.fileName
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                    Layout.fillWidth: true
                }
                Label {
                    text: Fmt.size(row.fileSize)
                          + (row.isPartFile ? "  ·  " + qsTr("downloading") : "")
                          + (row.ed3kOnly ? "  ·  ed3k" : "")
                          + (row.uploadingClients > 0 ? "  ·  " + qsTr("↑ %1").arg(Fmt.speed(row.uploadDataRate)) : "")
                    opacity: 0.7
                    font.pixelSize: 12
                }
            }
            // an archive: tap looks inside, a long press opens the file
            onClicked: Archive.isArchive(row.fileName) ? page.contentsRequested(row.hash, row.fileName)
                                                       : page.openRequested(row.hash, row.fileName)
            onPressAndHold: page.openRequested(row.hash, row.fileName)
        }
        EmptyState {
            visible: list.count === 0 && !Shared.loading
            title: Shared.filter.length > 0 ? qsTr("No match") : qsTr("Nothing shared")
            hint: Shared.error
        }
        ScrollIndicator.vertical: ScrollIndicator {}
    }
}
