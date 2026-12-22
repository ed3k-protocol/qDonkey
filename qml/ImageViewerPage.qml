import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// one picture, pinch to zoom
Page {
    id: page
    property url source
    property string fileName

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
            source: page.source
            asynchronous: true
            fillMode: Image.PreserveAspectFit
            width: flick.width
            height: flick.height
            transformOrigin: Item.TopLeft
        }
        PinchHandler {
            target: image
            minimumScale: 1
            maximumScale: 8
        }
    }
    BusyIndicator { anchors.centerIn: parent; running: image.status === Image.Loading }
    Label {
        anchors.centerIn: parent
        visible: image.status === Image.Error
        text: qsTr("Cannot show this picture")
    }
}
