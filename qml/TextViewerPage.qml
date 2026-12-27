import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// text, .nfo, .srt, logs: first 2 MiB
Page {
    id: page
    property string fileId
    property string fileName
    property bool truncated: false
    /// text in hand (a room file): shown as it is, nothing loaded
    property string initialText
    property string error

    Component.onCompleted: {
        if (initialText.length > 0)
            area.text = initialText
        else
            Opener.loadText(fileId, fileName)
    }

    Connections {
        target: Opener
        function onTextReady(name, text, truncated) {
            if (name !== page.fileName)
                return
            area.text = text
            page.truncated = truncated
        }
        function onFailed(text) { page.error = text }
    }

    header: PageHeader {
        back: true
        title: page.fileName
        titleElide: Text.ElideMiddle
        onBackClicked: page.StackView.view.pop()
        ToolButton {
            icon.source: Theme.icon("font")
            Accessible.name: qsTr("Fixed-width font")
            checkable: true
            onToggled: area.font.family = checked ? Fmt.monoFont() : ""
        }
    }

    ColumnLayout {
        anchors.fill: parent
        Label {
            visible: page.truncated
            text: qsTr("Only the start of the file is shown.")
            padding: 6
            opacity: 0.7
        }
        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            TextArea {
                id: area
                readOnly: true
                wrapMode: TextEdit.Wrap
                textFormat: TextEdit.PlainText
                selectByMouse: true
                background: null
                bottomPadding: 10 + page.SafeArea.margins.bottom
            }
        }
    }
    BusyIndicator { anchors.centerIn: parent; running: Opener.busy; visible: running }
    ColumnLayout {
        anchors.centerIn: parent
        width: parent.width - 40
        visible: page.error.length > 0 && area.text.length === 0
        Label {
            text: page.error
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            Layout.fillWidth: true
        }
        Button {
            text: qsTr("Try Again")
            Layout.alignment: Qt.AlignHCenter
            onClicked: { page.error = ""; Opener.loadText(page.fileId, page.fileName) }
        }
    }
}
