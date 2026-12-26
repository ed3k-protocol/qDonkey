import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtMultimedia
import qDonkey

// the file of a room post (room.md §2.6): picture, muted looping video or a small file line.
// The core fetches from room neighbours; this copies a ready file into the app cache.
ColumnLayout {
    id: view
    required property string room
    required property var media          // {root, size, type, name, width, height, state}
    property real maxWidth: 260

    signal openImage(url source, string name)
    signal openVideo(url source, string name)
    signal openText(string text, string name)
    /// no viewer for it
    signal openOther(url source, string name)
    /// .nzb / .torrent / .dlc: ask before it goes to the core
    signal askAdd(string root, string name)
    /// a file line: ask before the core fetches it
    signal askFetch(string root, string name)

    readonly property string root: media ? (media.root || "") : ""
    readonly property string kind: media ? RoomMedia.kind(media.type || "", media.name || "") : "file"
    readonly property int mediaState: media ? (media.state || 0) : 0
    readonly property bool visual: kind === "image" || kind === "video"
    property int revision: 0              // bumped when RoomMedia loads this root
    // `revision >= 0` makes the binding depend on it (a bare `revision;` is compiled away)
    readonly property string localUrl: revision >= 0 && root.length > 0 ? RoomMedia.url(root) : ""
    readonly property bool loading: revision >= 0 && root.length > 0 && RoomMedia.isLoading(root)
    property bool wanted: false           // the user tapped: load when the core has it

    visible: root.length > 0 && mediaState !== RoomMedia.Ignored
    spacing: 4

    function sizeText() { return Fmt.size(media.size || 0) }
    function maybeLoad() {
        if (mediaState === RoomMedia.Ready && localUrl.length === 0 && !loading
                && (wanted || (visual && Settings.roomMediaAuto))) {
            RoomMedia.load(root, media.type || "")
            revision++   // loading
        }
    }
    function tap() {
        if (localUrl.length > 0) {
            if (kind === "image")
                openImage(localUrl, media.name || "")
            else if (kind === "video")
                openVideo(localUrl, media.name || "")
            else if (kind === "text")
                openText(RoomMedia.text(root), media.name || "")
            else if (kind === "file")
                openOther(localUrl, media.name || "")
            else
                askAdd(root, media.name || "")
            return
        }
        if (mediaState === RoomMedia.Ready) {
            wanted = true
            maybeLoad()
        } else if (mediaState !== RoomMedia.Fetching) {
            if (visual) {
                wanted = true
                RoomMedia.fetch(view.room, root)
            } else {
                askFetch(root, media.name || "")
            }
        }
    }

    onMediaStateChanged: maybeLoad()
    Component.onCompleted: maybeLoad()
    Connections {
        target: RoomMedia
        function onLoaded(r) { if (r === view.root) view.revision++ }
    }
    Connections {
        target: Settings
        function onSavingChanged() { view.maybeLoad() }
    }

    // picture, scaled into the bubble keeping its shape
    Image {
        visible: view.kind === "image" && view.localUrl.length > 0
        // by the app's own decoder: WebP and HEIC have no Qt plugin on a phone
        source: visible ? Opener.pictureUrl(view.localUrl) : ""
        sourceSize.width: view.maxWidth * 3
        asynchronous: true
        fillMode: Image.PreserveAspectFit
        Layout.preferredWidth: Math.min(view.maxWidth, (view.media.width || view.maxWidth))
        Layout.preferredHeight: (view.media.width > 0 && view.media.height > 0)
                                ? Layout.preferredWidth * view.media.height / view.media.width
                                : implicitHeight * Layout.preferredWidth / Math.max(1, implicitWidth)
        TapHandler { onTapped: view.tap() }
    }

    // video: muted and looping in the bubble, a tap plays it with sound
    Item {
        visible: view.kind === "video" && view.localUrl.length > 0
        Layout.preferredWidth: view.maxWidth
        Layout.preferredHeight: (view.media.width > 0 && view.media.height > 0)
                                ? view.maxWidth * view.media.height / view.media.width : view.maxWidth * 9 / 16
        Loader {
            anchors.fill: parent
            active: parent.visible
            sourceComponent: Video {
                source: view.localUrl
                muted: true
                loops: MediaPlayer.Infinite
                autoPlay: true
                fillMode: VideoOutput.PreserveAspectFit
            }
        }
        TapHandler { onTapped: view.tap() }
    }

    // not here yet: what a tap does
    ItemDelegate {
        visible: view.localUrl.length === 0 || !view.visual
        Layout.preferredWidth: view.maxWidth
        padding: 6
        enabled: !view.loading && view.mediaState !== RoomMedia.Fetching
        onClicked: view.tap()
        contentItem: RowLayout {
            spacing: 8
            BusyIndicator {
                visible: view.loading || view.mediaState === RoomMedia.Fetching
                running: visible
                Layout.preferredWidth: 24
                Layout.preferredHeight: 24
            }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                font.pixelSize: 13
                textFormat: Text.PlainText
                text: {
                    const n = view.media.name || ""
                    const s = view.sizeText()
                    if (view.loading || view.mediaState === RoomMedia.Fetching)
                        return qsTr("Loading %1...").arg(s)
                    if (view.kind === "image")
                        return view.mediaState === RoomMedia.Ready ? qsTr("Tap to show the picture (%1)").arg(s)
                             : view.mediaState === RoomMedia.Failed ? qsTr("Picture not found, tap to try again (%1)").arg(s)
                             : qsTr("Tap to download the picture (%1)").arg(s)
                    if (view.kind === "video")
                        return view.mediaState === RoomMedia.Ready ? qsTr("▶ Tap to show the video (%1)").arg(s)
                             : view.mediaState === RoomMedia.Failed ? qsTr("Video not found, tap to try again (%1)").arg(s)
                             : qsTr("▶ Tap to download the video (%1)").arg(s)
                    // a small file: text, download list
                    const action = view.localUrl.length > 0 || view.mediaState === RoomMedia.Ready
                                 ? (view.kind === "text" || view.kind === "file" ? qsTr("Open") : qsTr("Add to Core"))
                                 : view.mediaState === RoomMedia.Failed ? qsTr("Not found, tap to try again")
                                 : qsTr("Download")
                    return "📄 " + n + "  ·  " + s + "\n" + action
                }
            }
        }
    }
}
