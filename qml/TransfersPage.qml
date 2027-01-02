import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import qDonkey

// minimal transfer window: one list of downloads (ed3k, eD2K, on request the other networks),
// uploads (tapped: who gets it, in short), speeds, categories, file types
Page {
    id: page
    signal openRequested(string id, string name, real size)
    signal contentsRequested(string id, string name)

    function stateText(state, sources, transferring, error) {
        switch (state) {
        case 1: return qsTr("Paused")
        case 2: return qsTr("Verifying")
        case 3: return qsTr("Complete")
        case 4: return error && error.length > 0 ? qsTr("Failed: %1").arg(error) : qsTr("Failed")
        default: return transferring > 0 ? qsTr("%1 of %2 sources").arg(transferring).arg(sources)
                                         : (sources > 0 ? qsTr("%1 sources").arg(sources) : qsTr("Looking for sources"))
        }
    }
    function priorityText(p) {
        return [qsTr("Low"), qsTr("Normal"), qsTr("High"), qsTr("Very high"), qsTr("Very low")][p] || ""
    }
    // a torrent has no priority or category in eMule Qt
    function hasPlace(row) { return row.network !== "torrent" }

    Binding { target: Transfers; property: "active"; value: page.visible && Core.connected }
    Binding { target: Transfers; property: "view"; value: which.currentIndex }

    header: PageHeader {
        title: qsTr("Transfers")
        ToolButton {
            icon.source: Theme.icon("add")
            Accessible.name: qsTr("Add Download...")
            onClicked: addDialog.open()
        }
        MoreButton {
            MenuItem { text: qsTr("Pause All"); enabled: which.currentIndex === 0; onTriggered: Transfers.pauseAll() }
            MenuItem { text: qsTr("Resume All"); enabled: which.currentIndex === 0; onTriggered: Transfers.resumeAll() }
            MenuItem { text: qsTr("Clear Completed Downloads"); enabled: which.currentIndex === 0 && Transfers.hasCompleted; onTriggered: Transfers.clearCompleted() }
        }
        below: [
            TabBar {
                id: which
                Layout.fillWidth: true
                Layout.leftMargin: Theme.ios ? 16 : 0
                Layout.rightMargin: Theme.ios ? 16 : 0
                TabButton { text: qsTr("Downloads (%1)").arg(Transfers.downloads.loaded || Transfers.downloads.count > 0 ? Transfers.downloads.count : "…") }
                TabButton { text: qsTr("Uploads (%1)").arg(Transfers.uploads.loaded || Transfers.uploads.count > 0 ? Transfers.uploads.count : "…") }
            },
            RowLayout {
                spacing: 8
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.bottomMargin: downloadsOnly.visible ? 0 : 8
                TypeFilter {
                    key: Transfers.typeFilter
                    onChosen: (key) => Transfers.typeFilter = key
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                }
                // download categories (desktop: category tabs); only when there are some
                ComboBox {
                    id: categoryBox
                    visible: which.currentIndex === 0 && Transfers.categories.count > 1
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    model: {
                        const list = [qsTr("All categories")]
                        for (let i = 0; i < Transfers.categories.count; ++i)
                            list.push(Transfers.categories.get(i).title)
                        return list
                    }
                    currentIndex: Transfers.categoryFilter + 1
                    onActivated: (i) => Transfers.categoryFilter = i - 1
                }
            },
            // torrents, Usenet and hosters have windows of their own on the desktop
            Switch {
                id: downloadsOnly
                visible: which.currentIndex === 0 && Status.otherNetworks
                text: qsTr("Show all downloads")
                checked: Transfers.allNetworks
                onToggled: Transfers.allNetworks = checked
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
            }
        ]
    }

    // one download row
    Component {
        id: downloadRow
        TransferRow {
            required property var row
            name: row.name
            progress: row.progress
            rate: row.rate
            dimmed: row.state === 1
            networks: row.networks
            status: page.stateText(row.state, row.sources, row.transferring, row.error)
                    + (row.category > 0 && Transfers.categoryFilter < 0 ? "  ·  " + Transfers.categoryTitle(row.category) : "")
            detail: Fmt.size(row.done) + " / " + Fmt.size(row.size)
                    + (row.rate > 0 ? "  " + Fmt.eta(row.size - row.done, row.rate) : "")
            onClicked: actions.show(row)
        }
    }

    FileMenu {
        id: fileMenu
        onOpenRequested: (id, name, size) => page.openRequested(id, name, size)
        onContentsRequested: (id, name) => page.contentsRequested(id, name)
    }

    StackLayout {
        anchors.fill: parent
        currentIndex: which.currentIndex

        ListView {
            id: downloadList
            clip: true
            model: Transfers.downloads
            bottomMargin: Theme.barSpace
            delegate: downloadRow
            footer: Button {
                visible: Transfers.hasCompleted
                height: visible ? implicitHeight : 0
                width: downloadList.width
                flat: true
                text: qsTr("Clear Completed Downloads")
                onClicked: Transfers.clearCompleted()
            }
            ListLoading {
                visible: downloadList.count === 0 && !Transfers.downloads.loaded
                text: Transfers.ed3kStarting && !Transfers.ed3kRunning ? qsTr("The ed3k node is starting...") : qsTr("Loading downloads...")
            }
            EmptyState {
                visible: downloadList.count === 0 && Transfers.downloads.loaded
                readonly property bool filtered: Transfers.typeFilter !== "" || Transfers.categoryFilter >= 0
                title: filtered ? qsTr("No match") : qsTr("No downloads")
                hint: filtered ? "" : Transfers.ed3kRunning ? qsTr("Find files under Search, or add a link.")
                                                            : qsTr("The ed3k node is off. Turn it on under Core.")
            }
            ScrollIndicator.vertical: ScrollIndicator {}
        }

        ListView {
            id: uploads
            clip: true
            model: Transfers.uploads
            bottomMargin: Theme.barSpace
            section.property: "waiting"
            section.delegate: Label {
                required property string section
                text: section === "true" ? qsTr("Waiting") : qsTr("Uploading")
                font.pixelSize: 14
                font.weight: Font.DemiBold
                color: Theme.secondary
                leftPadding: 16
                topPadding: 12
                bottomPadding: 4
            }
            delegate: TransferRow {
                required property var row
                name: row.name
                rate: row.rate
                dimmed: row.waiting
                networks: [row.network]
                status: row.peer
                detail: row.waiting ? (row.queueRank > 0 ? qsTr("#%1 in queue").arg(row.queueRank) : "")
                                    : Fmt.size(row.sent)
                onClicked: peer.show(row.key)
                // a torrent's peer names no file of the core
                onPressAndHold: row.fileId ? fileMenu.show({ id: row.fileId, name: row.name, size: row.size, complete: row.complete }, this)
                                           : peer.show(row.key)
            }
            ListLoading {
                visible: uploads.count === 0 && !Transfers.uploads.loaded
                text: qsTr("Loading uploads...")
            }
            EmptyState {
                visible: uploads.count === 0 && Transfers.uploads.loaded
                title: qsTr("Nothing uploading")
            }
            ScrollIndicator.vertical: ScrollIndicator {}
        }
    }

    // who gets this upload: the desktop's Client Details in short
    Drawer {
        id: peer
        function show(key) { UploadDetails.show(key); open() }
        edge: Qt.BottomEdge
        width: page.width
        height: Math.min(page.height * 0.9, peerSheet.implicitHeight + 24 + topPadding + bottomPadding)
        Binding { target: UploadDetails; property: "active"; value: peer.opened && Core.connected }

        ColumnLayout {
            id: peerSheet
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            spacing: 8
            RowLayout {
                spacing: 8
                NetworkIcons { networks: UploadDetails.network ? [UploadDetails.network] : []; size: 20 }
                Label {
                    text: UploadDetails.name
                    textFormat: Text.PlainText
                    font.bold: true
                    font.pixelSize: 17
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
            }
            Label {
                text: UploadDetails.fileName
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                maximumLineCount: 3
                elide: Text.ElideRight
                opacity: 0.75
                Layout.fillWidth: true
            }
            Repeater {
                model: UploadDetails.rows
                RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 12
                    Label { text: modelData.label; opacity: 0.6 }
                    Label {
                        text: modelData.value
                        textFormat: Text.PlainText
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideMiddle
                        Layout.fillWidth: true
                    }
                }
            }
            Label {
                visible: UploadDetails.ended
                text: qsTr("This upload has ended.")
                opacity: 0.6
            }
        }
    }

    // row actions as a bottom sheet
    Drawer {
        id: actions
        property var row: ({})
        function show(r) { row = r; open() }
        edge: Qt.BottomEdge
        width: page.width
        height: sheet.implicitHeight + 12 + topPadding + bottomPadding

        ColumnLayout {
            id: sheet
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 16
            anchors.rightMargin: 16
            spacing: 8
            Label {
                text: actions.row.name || ""
                textFormat: Text.PlainText
                font.bold: true
                elide: Text.ElideMiddle
                Layout.fillWidth: true
            }
            RowLayout {
                spacing: 8
                NetworkIcons { id: sheetNet; networks: actions.row.networks || [] }
                Label { text: sheetNet.nameOf(actions.row.network); opacity: 0.7 }
            }
            Label {
                visible: page.hasPlace(actions.row)
                text: qsTr("Priority: %1").arg(page.priorityText(actions.row.priority))
                opacity: 0.7
            }
            Button {
                text: actions.row.state === 3 ? fileMenu.verb(actions.row.name || "") : qsTr("Play / Open While Downloading")
                enabled: (actions.row.streamId || "").length > 0
                Layout.fillWidth: true
                onClicked: {
                    actions.close()
                    if (actions.row.state !== 3 && !Status.downloadSeeking)
                        seekHint.open()
                    page.openRequested(actions.row.streamId, actions.row.name, actions.row.size)
                }
            }
            Button {
                text: qsTr("Share File...")
                visible: actions.row.state === 3 && (actions.row.streamId || "").length > 0
                enabled: !Opener.busy
                Layout.fillWidth: true
                onClicked: { actions.close(); Opener.saveAndShare(actions.row.streamId, actions.row.name) }
            }
            Button {
                text: qsTr("Contents")
                // the core lists eD2K and ed3k ones
                visible: (actions.row.streamId || "").length > 0 && !actions.row.streamId.includes("|") && Archive.isArchive(actions.row.name || "")
                Layout.fillWidth: true
                onClicked: {
                    actions.close()
                    page.contentsRequested(actions.row.streamId, actions.row.name)
                }
            }
            Button {
                text: actions.row.state === 1 ? qsTr("Resume") : qsTr("Pause")
                visible: actions.row.state === 0 || actions.row.state === 1
                Layout.fillWidth: true
                onClicked: {
                    Transfers.control(actions.row.id, actions.row.state === 1 ? Transfers.Resume
                                                                                       : Transfers.Pause)
                    actions.close()
                }
            }
            ComboBox {
                visible: (actions.row.state === 0 || actions.row.state === 1) && page.hasPlace(actions.row)
                Layout.fillWidth: true
                model: [qsTr("Very low"), qsTr("Low"), qsTr("Normal"), qsTr("High"), qsTr("Very high")]
                // eMule order: 4 very low, 0 low, 1 normal, 2 high, 3 very high
                readonly property var values: [4, 0, 1, 2, 3]
                currentIndex: Math.max(0, values.indexOf(actions.row.priority))
                onActivated: (i) => Transfers.control(actions.row.id, Transfers.Priority, values[i])
            }
            RowLayout {
                visible: Transfers.categories.count > 1 && actions.row.state !== 3 && page.hasPlace(actions.row)
                Layout.fillWidth: true
                Label { text: qsTr("Category") }
                ComboBox {
                    Layout.fillWidth: true
                    model: {
                        const list = []
                        for (let i = 0; i < Transfers.categories.count; ++i)
                            list.push(Transfers.categories.get(i).title)
                        return list
                    }
                    currentIndex: actions.row.category || 0
                    onActivated: (i) => Transfers.control(actions.row.id, Transfers.Category, i)
                }
            }
            Button {
                text: actions.row.state === 3 ? qsTr("Remove from List") : qsTr("Cancel Download")
                Layout.fillWidth: true
                onClicked: { actions.close(); cancelDialog.open() }
            }
        }
    }

    Dialog {
        id: cancelDialog
        anchors.centerIn: parent
        title: actions.row.state === 3 ? qsTr("Remove from the list?") : qsTr("Cancel this download?")
        standardButtons: Dialog.Yes | Dialog.No
        onAccepted: Transfers.control(actions.row.id, Transfers.Cancel)
    }

    Dialog {
        id: seekHint
        anchors.centerIn: parent
        title: qsTr("Seeking is off")
        standardButtons: Dialog.Ok
        Label {
            width: Math.min(290, page.width - 100)
            wrapMode: Text.WordWrap
            text: qsTr("Parts not downloaded yet play as silence or garbage. Turn on "
                       + "\"Seeking in downloads\" under Core to fetch them first.")
        }
    }

    Dialog {
        id: addDialog
        anchors.centerIn: parent
        title: qsTr("Add Download")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(page.width - 32, 420)
        ColumnLayout {
            anchors.fill: parent
            InputField {
                id: linkField
                placeholderText: qsTr("magnet, ed2k or ed3k link")
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhUrlCharactersOnly
                Layout.fillWidth: true
            }
            RowLayout {
                Button { text: qsTr("Paste"); onClicked: { linkField.clear(); linkField.paste() } }
                Button { text: qsTr("Scan QR Code"); onClicked: scan.open() }
            }
            Button {
                text: qsTr("Open File (.torrent, .dlc, .nzb)...")
                Layout.fillWidth: true
                onClicked: { addDialog.close(); filePicker.open() }
            }
        }
        onAccepted: { Transfers.addLink(linkField.text); linkField.clear() }
    }

    // no name filters: phones know no type for .dlc and would grey it out
    FileDialog {
        id: filePicker
        title: qsTr("Add Download")
        onAccepted: Transfers.addFile(selectedFile)
    }

    ScanPopup {
        id: scan
        hint: qsTr("Point the camera at the link's QR code")
        onScanned: (text) => { linkField.text = text; addDialog.open() }
    }

    Label {
        visible: Transfers.error.length > 0
        text: Transfers.error
        textFormat: Text.PlainText
        color: Theme.error
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.barSpace
        anchors.horizontalCenter: parent.horizontalCenter
        padding: 8
    }
}
