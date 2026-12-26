import QtQuick

// white dots going round, seen on black and on any picture (the styles' BusyIndicator is not)
Item {
    id: spinner
    property bool running: false
    implicitWidth: 56
    implicitHeight: 56
    visible: running

    Rectangle {
        anchors.fill: parent
        anchors.margins: -10
        radius: width / 2
        color: "#80000000"
    }
    Item {
        anchors.fill: parent
        Repeater {
            model: 10
            Rectangle {
                required property int index
                readonly property real angle: index * 2 * Math.PI / 10
                width: spinner.width / 8
                height: width
                radius: width / 2
                color: "white"
                opacity: 0.15 + 0.085 * index
                x: spinner.width / 2 + Math.cos(angle) * (spinner.width - width) / 2 - width / 2
                y: spinner.height / 2 + Math.sin(angle) * (spinner.height - height) / 2 - height / 2
            }
        }
        RotationAnimation on rotation {
            running: spinner.running
            loops: Animation.Infinite
            from: 0
            to: 360
            duration: 1000
        }
    }
}
