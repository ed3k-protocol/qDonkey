import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qDonkey

// a switch as a row of a settings card; iOS parts the rows with a hairline
Switch {
    id: row
    Layout.fillWidth: true
    Rectangle {
        visible: Theme.ios && row.y > 0
        width: parent.width
        height: 0.5
        color: Theme.line
    }
}
