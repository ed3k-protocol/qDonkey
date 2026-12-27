import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Layouts
import QtMultimedia
import qDonkey

// video / audio from the stream proxy (a download plays while it downloads). Untouched for a few
// seconds a video takes the whole screen (Main hides the app's bars while `immersive`)
Page {
    id: page
    property url source
    property string fileName
    property bool audioOnly: false
    property bool controlsShown: true
    readonly property bool immersive: !controlsShown && !audioOnly
    readonly property bool playing: player.playbackState === MediaPlayer.PlayingState
    property string fileId                // of the core; else `source` is a local file
    property string errorText
    readonly property bool failed: errorText.length > 0
    // the clock stands still although it should play: loading, or out of data on the way
    property bool stuck: true
    readonly property bool buffering: !failed && playing
        && (stuck || player.mediaStatus === MediaPlayer.LoadingMedia || player.mediaStatus === MediaPlayer.StalledMedia)

    title: fileName
    background: Rectangle { color: page.audioOnly ? palette.window : "black" }
    StackView.onRemoved: player.stop()

    function touched() {
        controlsShown = true
        idle.restart()
    }
    function seek(ms) {
        stuck = true
        player.setPosition(Math.max(0, ms))
        touched()
    }

    header: PageHeader {
        visible: !page.immersive
        back: true
        title: page.fileName
        titleElide: Text.ElideMiddle
        onBackClicked: page.StackView.view.pop()
    }

    MediaPlayer {
        id: player
        source: page.source
        videoOutput: video
        audioOutput: AudioOutput {}
        Component.onCompleted: play()
        onErrorOccurred: (error, text) => {
            page.errorText = text.length > 0 ? text : " "
            page.controlsShown = true
        }
        onPlaybackStateChanged: page.touched()
    }

    // the screen stays on and unlocked while it plays
    Binding { target: Display; property: "keepOn"; value: page.playing && !page.failed }
    Component.onDestruction: Display.keepOn = false

    Timer {
        id: idle
        interval: 3500
        running: page.playing && page.controlsShown && !page.audioOnly && !page.failed && !position.pressed
        onTriggered: page.controlsShown = false
    }
    Timer {
        property real last: -1
        property int still: 0
        interval: 400
        repeat: true
        running: page.playing
        onTriggered: {
            still = player.position === last ? still + 1 : 0
            if (still >= 2)
                page.stuck = true
            else if (still === 0 && last >= 0)
                page.stuck = false
            last = player.position
        }
        onRunningChanged: { last = -1; still = 0 }
    }

    VideoOutput {
        id: video
        anchors.fill: parent
        visible: !page.audioOnly
    }
    IconImage {
        visible: page.audioOnly
        anchors.centerIn: parent
        width: 96
        height: 96
        sourceSize: Qt.size(96, 96)
        source: Theme.icon("music")
        color: Theme.secondary
    }
    Spinner {
        anchors.centerIn: parent
        running: page.buffering
    }
    // a format the phone's player does not know: other apps may
    Rectangle {
        visible: page.failed
        anchors.centerIn: parent
        width: Math.min(parent.width - 32, 420)
        height: elsewhere.implicitHeight + 32
        radius: 10
        color: palette.window
        OpenElsewhere {
            id: elsewhere
            anchors.centerIn: parent
            width: parent.width - 32
            fileId: page.fileId
            source: page.source
            fileName: page.fileName
            reason: qsTr("This file cannot be played here.") + "\n" + page.errorText
        }
    }
    TapHandler {
        enabled: !page.audioOnly && !page.failed
        onTapped: {
            if (page.controlsShown && page.playing)
                page.controlsShown = false
            else
                page.touched()
        }
    }

    footer: ToolBar {
        visible: !page.immersive
        contentItem: ColumnLayout {
            Slider {
                id: position
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                from: 0
                to: Math.max(player.duration, 1)
                value: player.position
                enabled: player.seekable
                onMoved: page.seek(value)
            }
            RowLayout {
                spacing: 10
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.bottomMargin: 8
                ToolButton {
                    icon.source: Theme.icon(page.playing ? "pause" : "play")
                    Accessible.name: page.playing ? qsTr("Pause") : qsTr("Play")
                    onClicked: page.playing ? player.pause() : player.play()
                }
                Label {
                    text: Fmt.duration(player.position / 1000) + " / " + Fmt.duration(player.duration / 1000)
                    Layout.fillWidth: true
                }
                ToolButton { icon.source: Theme.icon("back10"); Accessible.name: qsTr("Back 10 seconds"); onClicked: page.seek(player.position - 10000) }
                ToolButton { icon.source: Theme.icon("forward30"); Accessible.name: qsTr("Forward 30 seconds"); onClicked: page.seek(player.position + 30000) }
            }
        }
    }
}
