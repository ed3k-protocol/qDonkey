import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// ↓ down ↑ up, B/s
RowLayout {
    property real down: 0
    property real up: 0
    spacing: 10
    Label { text: "↓ " + (Fmt.speed(down) || "0"); font.pixelSize: 13; color: Theme.secondary }
    Label { text: "↑ " + (Fmt.speed(up) || "0"); font.pixelSize: 13; color: Theme.secondary }
}
