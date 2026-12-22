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
    }

    header: ToolBar {
        RowLayout {
            anchors.fill: parent
            ToolButton { text: "‹"; font.pixelSize: 22; onClicked: page.StackView.view.pop() }
            Label { textFormat: Text.PlainText; text: page.fileName; elide: Text.ElideMiddle; Layout.fillWidth: true }
            ToolButton {
                text: "Aa"
                checkable: true
                onToggled: area.font.family = checked ? Fmt.monoFont() : ""
            }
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
            }
        }
    }
    BusyIndicator { anchors.centerIn: parent; running: Opener.busy }
}
