import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// keyword search through the core: all networks, ed3k alone or its live channels
Page {
    id: page

    Binding { target: Search; property: "active"; value: page.visible && Core.connected }

    header: PageHeader {
        title: qsTr("Search")
        BusyIndicator { running: Search.running; visible: running; Layout.preferredHeight: 28; Layout.preferredWidth: 28 }
        ToolButton {
            visible: Search.running
            icon.source: Theme.icon("stop")
            Accessible.name: qsTr("Stop")
            onClicked: Search.stop()
        }
        below: SearchField {
            id: query
            placeholderText: [qsTr("Search all networks"), qsTr("Search ed3k"),
                              qsTr("Search live channels")][Search.network]
            // Android: default is "Next" (Tab to the button) when another control can take focus
            EnterKey.type: Qt.EnterKeySearch
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.bottomMargin: 8
            onAccepted: { Search.start(text); focus = false }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            spacing: 8
            ComboBox {
                model: [qsTr("All networks"), "ed3k", qsTr("Live channels")]
                currentIndex: Search.network
                onActivated: (i) => {
                    Search.network = i
                    currentIndex = Qt.binding(() => Search.network)
                }
                Layout.fillWidth: true
                Layout.preferredWidth: 1
            }
            TypeFilter {
                key: Search.typeFilter
                onChosen: (key) => Search.typeFilter = key
                Layout.fillWidth: true
                Layout.preferredWidth: 1
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.topMargin: 8
            Label { text: qsTr("Sort by"); color: Theme.secondary; font.pixelSize: 15 }
            ComboBox {
                model: [qsTr("Sources"), qsTr("Size"), qsTr("Name"), qsTr("Order found")]
                currentIndex: Search.sort
                onActivated: (i) => {
                    Search.sort = i
                    currentIndex = Qt.binding(() => Search.sort)
                    list.positionViewAtBeginning()
                }
                Layout.fillWidth: true
            }
            RoundAction {
                size: Theme.ios ? 36 : 40
                icon.source: Theme.icon(Search.sortDescending ? "down" : "up")
                text: Search.sortDescending ? qsTr("Descending") : qsTr("Ascending")
                onClicked: {
                    Search.sortDescending = !Search.sortDescending
                    list.positionViewAtBeginning()
                }
            }
        }
        // one row per file found on several networks, as on the desktop
        Switch {
            visible: Status.candidates && Search.network === Search.All
            text: qsTr("Merge networks")
            checked: Search.mergeNetworks
            onToggled: Search.mergeNetworks = checked
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
        }
        Label {
            visible: text.length > 0
            textFormat: Text.PlainText
            text: Search.stateText
            font.pixelSize: 13
            color: Theme.secondary
            elide: Text.ElideRight
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.rightMargin: 16
            Layout.topMargin: 4
        }

        ListView {
            id: list
            // at the top: better results that come go above, and are shown
            property bool atTop: true
            onMovementEnded: atTop = atYBeginning
            Connections {
                target: Search.results
                function onCountChanged() { if (list.atTop && !list.moving) list.positionViewAtBeginning() }
            }
            clip: true
            model: Search.results
            bottomMargin: Theme.barSpace
            Layout.fillWidth: true
            Layout.fillHeight: true
            delegate: ItemDelegate {
                required property var row
                width: list.width
                // verdict 1 fake, 2 harmful, 3 spam (filter-list.md)
                readonly property bool flagged: row.ed3kVerdict > 0 && row.ed3kVerdict < 4 || row.isSpam === true
                opacity: row.ed3kHidden ? 0.4 : 1
                contentItem: ColumnLayout {
                    spacing: 2
                    Label {
                        text: row.fileName
                        textFormat: Text.PlainText
                        elide: Text.ElideMiddle
                        color: flagged ? Theme.error : palette.text
                        Layout.fillWidth: true
                    }
                    RowLayout {
                        spacing: 8
                        NetworkIcons { networks: row.networks }
                        Label {
                            // knownType: 1 shared, 2 downloading, 3 downloaded before (SearchFile::KnownType)
                            text: Fmt.size(row.fileSize) + "  ·  " + qsTr("%1 sources").arg(row.sources)
                                  + (row.knownType === 1 ? "  ·  " + qsTr("shared") :
                                     row.knownType === 2 ? "  ·  " + qsTr("downloading") : "")
                            opacity: 0.7
                            font.pixelSize: 12
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                    }
                }
                onClicked: confirm.ask(row.hash, row.fileName, row.fileSize, flagged)
            }
            ListLoading {
                visible: list.count === 0 && Search.running
                text: qsTr("Searching...")
            }
            EmptyState {
                visible: list.count === 0 && !Search.running
                title: Search.lastQuery.length > 0 ? qsTr("Nothing found") : qsTr("Search for files")
                hint: Search.error
            }
            ScrollIndicator.vertical: ScrollIndicator {}
        }
    }

    Dialog {
        id: confirm
        property string hash
        property bool flagged: false
        function ask(h, name, size, isFlagged) {
            hash = h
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
                color: Theme.error
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }
        }
        onAccepted: Search.download(hash)
    }
}
