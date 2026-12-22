import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import qDonkey

// video / audio from the stream proxy (a download plays while it downloads)
Page {
    id: page
    property url source
    property string fileName
    property bool audioOnly: false

    title: fileName
    StackView.onRemoved: player.stop()

    header: ToolBar {
        RowLayout {
            anchors.fill: parent
            ToolButton { text: "‹"; font.pixelSize: 22; onClicked: page.StackView.view.pop() }
            Label { textFormat: Text.PlainText; text: page.fileName; elide: Text.ElideMiddle; Layout.fillWidth: true }
        }
    }

    MediaPlayer {
        id: player
        source: page.source
        videoOutput: video
        audioOutput: AudioOutput {}
        Component.onCompleted: play()
        onErrorOccurred: (error, text) => errorLabel.text = text
    }

    Rectangle {
        anchors.fill: parent
        color: "black"
        VideoOutput {
            id: video
            anchors.fill: parent
            visible: !page.audioOnly
        }
        Label {
            visible: page.audioOnly
            anchors.centerIn: parent
            text: "♪"
            font.pixelSize: 96
            color: "white"
        }
        BusyIndicator {
            anchors.centerIn: parent
            running: player.mediaStatus === MediaPlayer.LoadingMedia || player.mediaStatus === MediaPlayer.BufferingMedia
                     || player.mediaStatus === MediaPlayer.StalledMedia
        }
        Label {
            id: errorLabel
            textFormat: Text.PlainText
            anchors.centerIn: parent
            color: "tomato"
            wrapMode: Text.WordWrap
            width: parent.width - 40
            horizontalAlignment: Text.AlignHCenter
        }
        TapHandler { onTapped: controls.visible = !controls.visible }
    }

    footer: ToolBar {
        id: controls
        ColumnLayout {
            anchors.fill: parent
            Slider {
                Layout.fillWidth: true
                from: 0
                to: Math.max(player.duration, 1)
                value: player.position
                enabled: player.seekable
                onMoved: player.setPosition(value)
            }
            RowLayout {
                Layout.fillWidth: true
                ToolButton {
                    text: player.playbackState === MediaPlayer.PlayingState ? "❚❚" : "▶"
                    onClicked: player.playbackState === MediaPlayer.PlayingState ? player.pause() : player.play()
                }
                Label {
                    text: Fmt.duration(player.position / 1000) + " / " + Fmt.duration(player.duration / 1000)
                    Layout.fillWidth: true
                }
                ToolButton { text: "−10s"; onClicked: player.setPosition(Math.max(0, player.position - 10000)) }
                ToolButton { text: "+30s"; onClicked: player.setPosition(player.position + 30000) }
            }
        }
    }
}
