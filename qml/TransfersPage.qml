import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// minimal transfer window: ed3k and eD2K downloads, uploads, speeds, categories; no client details
Page {
    id: page
    signal openRequested(string id, string name)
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
    function idOf(row) { return row.root || row.hash || "" }

    Binding { target: Transfers; property: "active"; value: page.visible && Core.connected }
    Binding { target: Transfers; property: "view"; value: which.currentIndex }

    header: ToolBar {
        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            RowLayout {
                Layout.fillWidth: true
                TabBar {
                    id: which
                    Layout.fillWidth: true
                    TabButton { text: qsTr("ed3k (%1)").arg(Transfers.downloads.count) }
                    TabButton { text: qsTr("eD2K (%1)").arg(Transfers.ed2kDownloads.count) }
                    TabButton { text: qsTr("Uploads (%1)").arg(Transfers.uploads.count) }
                }
                ToolButton {
                    text: "⋮"
                    onClicked: menu.open()
                    Menu {
                        id: menu
                        MenuItem { text: qsTr("Add ed3k Link..."); onTriggered: addDialog.open() }
                        MenuItem { text: qsTr("Pause All"); enabled: which.currentIndex < 2; onTriggered: Transfers.pauseAll() }
                        MenuItem { text: qsTr("Resume All"); enabled: which.currentIndex < 2; onTriggered: Transfers.resumeAll() }
                        MenuItem { text: qsTr("Clear Completed"); enabled: which.currentIndex < 2; onTriggered: Transfers.clearCompleted() }
                    }
                }
            }
            // download categories (desktop: category tabs); only when there are some
            ComboBox {
                id: categoryBox
                visible: which.currentIndex < 2 && Transfers.categories.count > 1
                Layout.fillWidth: true
                Layout.leftMargin: 8
                Layout.rightMargin: 8
                model: {
                    const list = [qsTr("All categories")]
                    for (let i = 0; i < Transfers.categories.count; ++i)
                        list.push(Transfers.categories.get(i).title)
                    return list
                }
                currentIndex: Transfers.categoryFilter + 1
                onActivated: (i) => Transfers.categoryFilter = i - 1
            }
        }
    }

    // one download row (ed3k and eD2K lists)
    Component {
        id: downloadRow
        TransferRow {
            required property var row
            name: row.name
            progress: row.progress
            rate: row.rate
            dimmed: row.state === 1
            status: page.stateText(row.state, row.sources, row.transferring, row.error)
                    + (row.category > 0 && Transfers.categoryFilter < 0 ? "  ·  " + Transfers.categoryTitle(row.category) : "")
            detail: Fmt.size(row.done) + " / " + Fmt.size(row.size)
                    + (row.rate > 0 ? "  " + Fmt.eta(row.size - row.done, row.rate) : "")
            onClicked: actions.show(row)
        }
    }

    StackLayout {
        anchors.fill: parent
        currentIndex: which.currentIndex

        ListView {
            id: ed3kList
            clip: true
            model: Transfers.downloads
            delegate: downloadRow
            EmptyState {
                visible: ed3kList.count === 0
                title: Transfers.ed3kRunning ? qsTr("No ed3k downloads") : qsTr("The ed3k node is off")
                hint: Transfers.ed3kRunning ? qsTr("Find files under Search, or add an ed3k link.")
                                            : qsTr("Turn it on under Core.")
            }
            ScrollIndicator.vertical: ScrollIndicator {}
        }

        ListView {
            id: ed2kList
            clip: true
            model: Transfers.ed2kDownloads
            delegate: downloadRow
            EmptyState {
                visible: ed2kList.count === 0
                title: qsTr("No eD2K downloads")
                hint: qsTr("eD2K downloads are added on the computer or by link.")
            }
            ScrollIndicator.vertical: ScrollIndicator {}
        }

        ListView {
            id: uploads
            clip: true
            model: Transfers.uploads
            section.property: "waiting"
            section.delegate: Label {
                required property string section
                text: section === "true" ? qsTr("Waiting") : qsTr("Uploading")
                font.bold: true
                padding: 8
            }
            delegate: TransferRow {
                required property var row
                name: row.name
                rate: row.rate
                dimmed: row.waiting
                status: row.peer + "  ·  " + row.network
                detail: row.waiting ? (row.queueRank > 0 ? qsTr("#%1 in queue").arg(row.queueRank) : "")
                                    : Fmt.size(row.sent)
            }
            EmptyState {
                visible: uploads.count === 0
                title: qsTr("Nothing uploading")
            }
            ScrollIndicator.vertical: ScrollIndicator {}
        }
    }

    // row actions as a bottom sheet
    Drawer {
        id: actions
        property var row: ({})
        function show(r) { row = r; open() }
        edge: Qt.BottomEdge
        width: page.width
        height: sheet.implicitHeight + 24

        ColumnLayout {
            id: sheet
            anchors.fill: parent
            anchors.margins: 12
            Label {
                text: actions.row.name || ""
                textFormat: Text.PlainText
                font.bold: true
                elide: Text.ElideMiddle
                Layout.fillWidth: true
            }
            Label {
                text: qsTr("Priority: %1").arg(page.priorityText(actions.row.priority))
                opacity: 0.7
            }
            Button {
                text: actions.row.state === 3 ? qsTr("Open") : qsTr("Play / Open While Downloading")
                enabled: (actions.row.streamId || "").length > 0
                Layout.fillWidth: true
                onClicked: {
                    actions.close()
                    if (actions.row.state !== 3 && !Status.downloadSeeking)
                        seekHint.open()
                    page.openRequested(actions.row.streamId, actions.row.name)
                }
            }
            Button {
                text: qsTr("Contents")
                visible: (actions.row.streamId || "").length > 0 && Archive.isArchive(actions.row.name || "")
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
                    Transfers.control(page.idOf(actions.row), actions.row.state === 1 ? Transfers.Resume
                                                                                       : Transfers.Pause)
                    actions.close()
                }
            }
            ComboBox {
                visible: actions.row.state === 0 || actions.row.state === 1
                Layout.fillWidth: true
                model: [qsTr("Very low"), qsTr("Low"), qsTr("Normal"), qsTr("High"), qsTr("Very high")]
                // eMule order: 4 very low, 0 low, 1 normal, 2 high, 3 very high
                readonly property var values: [4, 0, 1, 2, 3]
                currentIndex: Math.max(0, values.indexOf(actions.row.priority))
                onActivated: (i) => Transfers.control(page.idOf(actions.row), Transfers.Priority, values[i])
            }
            RowLayout {
                visible: Transfers.categories.count > 1 && actions.row.state !== 3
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
                    onActivated: (i) => Transfers.control(page.idOf(actions.row), Transfers.Category, i)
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
        onAccepted: Transfers.control(page.idOf(actions.row), Transfers.Cancel)
    }

    Dialog {
        id: seekHint
        anchors.centerIn: parent
        title: qsTr("Seeking is off")
        standardButtons: Dialog.Ok
        Label {
            width: 280
            wrapMode: Text.WordWrap
            text: qsTr("Parts not downloaded yet play as silence or garbage. Turn on "
                       + "\"Seeking in downloads\" under Core to fetch them first.")
        }
    }

    Dialog {
        id: addDialog
        anchors.centerIn: parent
        title: qsTr("Add ed3k Link")
        standardButtons: Dialog.Ok | Dialog.Cancel
        width: Math.min(page.width - 32, 420)
        ColumnLayout {
            anchors.fill: parent
            TextField {
                id: linkField
                placeholderText: "ed3k:file?..."
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhUrlCharactersOnly
                Layout.fillWidth: true
            }
            RowLayout {
                Button { text: qsTr("Paste"); onClicked: { linkField.clear(); linkField.paste() } }
                Button { text: qsTr("Scan QR Code"); onClicked: scan.open() }
            }
        }
        onAccepted: { Transfers.addLink(linkField.text); linkField.clear() }
    }

    ScanPopup {
        id: scan
        hint: qsTr("Point the camera at the ed3k link's QR code")
        onScanned: (text) => { linkField.text = text; addDialog.open() }
    }

    Label {
        visible: Transfers.error.length > 0
        text: Transfers.error
        textFormat: Text.PlainText
        color: "tomato"
        anchors.bottom: parent.bottom
        anchors.horizontalCenter: parent.horizontalCenter
        padding: 8
    }
}
