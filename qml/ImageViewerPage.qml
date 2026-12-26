import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// one picture, pinch or double tap to zoom. A file of the core is fetched first (Main shows how
// far), then decoded by its bytes: HEIC, WebP and more where the phone knows them
Page {
    id: page
    property string fileId                // of the core, or
    property url source                   // a local file
    property string fileName
    property url shown: ""
    property string error: ""

    title: fileName
    Component.onCompleted: {
        if (fileId.length > 0)
            Opener.loadPicture(fileId)
        else
            shown = Opener.pictureUrl(source)
    }
    StackView.onRemoved: if (fileId.length > 0 && shown == "") Opener.cancel()

    Connections {
        target: Opener
        enabled: page.fileId.length > 0 && page.shown == ""
        function onPictureReady(id, url) { if (id === page.fileId) page.shown = url }
        function onFailed(text) { page.error = text }
    }

    header: ToolBar {
        RowLayout {
            anchors.fill: parent
            ToolButton { text: "‹"; font.pixelSize: 22; onClicked: page.StackView.view.pop() }
            Label { textFormat: Text.PlainText; text: page.fileName; elide: Text.ElideMiddle; Layout.fillWidth: true }
        }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        clip: true
        contentWidth: Math.max(width, image.width * image.scale)
        contentHeight: Math.max(height, image.height * image.scale)

        Image {
            id: image
            source: page.shown
            asynchronous: true
            cache: false
            mipmap: true
            fillMode: Image.PreserveAspectFit
            width: flick.width
            height: flick.height
            transformOrigin: Item.TopLeft
        }
        PinchHandler {
            target: image
            minimumScale: 1
            maximumScale: 8
            onActiveChanged: if (!active) flick.returnToBounds()
        }
        TapHandler { onDoubleTapped: { image.scale = image.scale > 1 ? 1 : 3; image.x = 0; image.y = 0 } }
    }
    BusyIndicator { anchors.centerIn: parent; running: image.status === Image.Loading; visible: running }
    ColumnLayout {
        anchors.centerIn: parent
        width: parent.width - 40
        visible: page.error.length > 0 || image.status === Image.Error || (page.fileId.length > 0 && page.shown == "" && !Opener.busy)
        Label {
            visible: image.status !== Image.Error
            text: page.error.length > 0 ? page.error : qsTr("Not loaded")
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            Layout.fillWidth: true
        }
        Button {
            visible: page.fileId.length > 0 && image.status !== Image.Error
            text: qsTr("Try Again")
            Layout.alignment: Qt.AlignHCenter
            onClicked: { page.error = ""; Opener.loadPicture(page.fileId) }
        }
        OpenElsewhere {
            visible: image.status === Image.Error
            fileId: page.fileId
            source: page.source
            fileName: page.fileName
            reason: qsTr("This phone cannot show this picture's format")
            Layout.fillWidth: true
        }
    }
}
