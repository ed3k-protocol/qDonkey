import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// the core's shared files: filter, then play / view / open; a long press has more
Page {
    id: page
    signal openRequested(string id, string name, real size)
    signal contentsRequested(string id, string name)

    Binding { target: Shared; property: "active"; value: page.visible && Core.connected }

    header: PageHeader {
        title: qsTr("Shared")
        BusyIndicator { running: Shared.loading && list.count > 0; visible: running; Layout.preferredHeight: 28; Layout.preferredWidth: 28 }
        below: RowLayout {
            spacing: 8
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.bottomMargin: 8
            SearchField {
                placeholderText: qsTr("Filter %n shared file(s)", "", Shared.total)
                Layout.fillWidth: true
                EnterKey.type: Qt.EnterKeyDone
                onTextChanged: Shared.filter = text
                onAccepted: focus = false
            }
            TypeFilter {
                key: Shared.typeFilter
                onChosen: (key) => Shared.typeFilter = key
                Layout.preferredWidth: 120
            }
        }
    }

    FileMenu {
        id: fileMenu
        onOpenRequested: (id, name, size) => page.openRequested(id, name, size)
        onContentsRequested: (id, name) => page.contentsRequested(id, name)
    }

    ListView {
        id: list
        anchors.fill: parent
        clip: true
        model: Shared.files
        bottomMargin: Theme.barSpace
        // the core sends the list in parts, the next one before its end shows
        onContentYChanged: if (contentY - originY + 3 * height > contentHeight) Shared.fetchMore()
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
            // an archive: tap looks inside
            onClicked: Archive.isArchive(row.fileName) ? page.contentsRequested(row.hash, row.fileName)
                                                       : page.openRequested(row.hash, row.fileName, row.fileSize)
            onPressAndHold: fileMenu.show({ id: row.hash, name: row.fileName, size: row.fileSize, complete: row.isPartFile !== true }, this)
        }
        ListLoading {
            visible: list.count === 0 && !Shared.files.loaded
            text: qsTr("Loading shared files...")
        }
        EmptyState {
            visible: list.count === 0 && Shared.files.loaded
            title: Shared.filter.length > 0 || Shared.typeFilter !== "" ? qsTr("No match") : qsTr("Nothing shared")
            hint: Shared.error
        }
        ScrollIndicator.vertical: ScrollIndicator {}
    }
}
