import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtMultimedia
import qDonkey

// full-screen camera that reads one QR code (pair link, ed3k link) and closes
Popup {
    id: popup
    signal scanned(string text)
    property string hint: qsTr("Point the camera at the code")

    parent: Overlay.overlay
    width: parent ? parent.width : 400
    height: parent ? parent.height : 800
    modal: true
    padding: 0
    closePolicy: Popup.CloseOnEscape

    onOpened: {
        scanner.active = true
        if (scanner.permission === 0)
            scanner.requestPermission()
    }
    onClosed: scanner.active = false

    readonly property bool allowed: scanner.permission === 1
    readonly property bool hasCamera: devices.videoInputs.length > 0

    MediaDevices { id: devices }

    CaptureSession {
        camera: Camera {
            id: camera
            active: popup.visible && popup.allowed && popup.hasCamera
        }
        videoOutput: viewfinder
    }

    QrScanner {
        id: scanner
        videoSink: viewfinder.videoSink
        active: false
        onFound: (text) => {
            scanner.active = false
            popup.close()
            popup.scanned(text)
        }
    }

    background: Rectangle { color: "black" }

    VideoOutput {
        id: viewfinder
        anchors.fill: parent
        fillMode: VideoOutput.PreserveAspectCrop
    }

    // aiming frame
    Rectangle {
        visible: camera.active
        anchors.centerIn: parent
        width: Math.min(parent.width, parent.height) * 0.65
        height: width
        color: "transparent"
        border.color: "white"
        border.width: 3
        radius: 12
        opacity: 0.8
    }

    ColumnLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 24
        spacing: 12

        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            color: "white"
            padding: 8
            // readable over any picture
            background: Rectangle { color: "#a0000000"; radius: 8 }
            text: !scanner.available() ? qsTr("This build cannot read QR codes.")
                  : !popup.hasCamera ? qsTr("No camera found.")
                  : scanner.permission === 2 ? qsTr("Camera access is off. Allow it in the phone's settings, or pick a screenshot of the code.")
                  : popup.hint
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 12
            Button {
                text: qsTr("Pick Picture...")
                onClicked: picker.open()
            }
            Button {
                text: qsTr("Cancel")
                onClicked: popup.close()
            }
        }
        Label {
            id: pickError
            visible: false
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            color: Theme.error
            text: qsTr("No QR code in that picture.")
        }
    }

    // a screenshot of the code (sent from the computer, or a photo taken earlier)
    FileDialog {
        id: picker
        title: qsTr("Picture with a QR Code")
        nameFilters: [qsTr("Pictures (*.png *.jpg *.jpeg *.webp)")]
        onAccepted: {
            const text = scanner.decodeFile(selectedFile)
            if (text.length === 0) {
                pickError.visible = true
                return
            }
            pickError.visible = false
            popup.close()
            popup.scanned(text)
        }
    }
}
