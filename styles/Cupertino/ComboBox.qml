pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Window
import QtQuick.Templates as T
import QtQuick.Controls.impl

// pop-up button: the choice and two chevrons
T.ComboBox {
    id: control
    implicitWidth: Math.max(implicitBackgroundWidth, implicitContentWidth + leftPadding + rightPadding)
    implicitHeight: implicitBackgroundHeight
    leftPadding: mirrored ? 34 : 14
    rightPadding: mirrored ? 14 : 34
    font.pixelSize: 15
    font.weight: Font.Medium
    opacity: enabled ? 1 : 0.4

    contentItem: Text {
        text: control.displayText
        font: control.font
        color: Ios.label
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
    indicator: ColorImage {
        x: control.mirrored ? 10 : control.width - width - 10
        y: (control.height - height) / 2
        width: 18
        height: 18
        sourceSize: Qt.size(18, 18)
        source: "image://icons/choose"
        color: Ios.secondary
    }
    background: Rectangle {
        implicitWidth: 120
        implicitHeight: 36
        radius: height / 2
        color: control.down ? Ios.pressed : Ios.fill
    }
    delegate: MenuItem {
        required property var model
        required property int index
        width: ListView.view ? ListView.view.width : implicitWidth
        text: control.textRole ? (model[control.textRole] ?? "") : (model.modelData ?? "")
        checkable: true
        checked: control.currentIndex === index
        highlighted: control.highlightedIndex === index
    }
    popup: T.Popup {
        x: (control.width - width) / 2
        y: control.height + 6
        width: Math.max(control.width, 230)
        height: Math.min(implicitContentHeight + 16, (control.Window.height || 600) - 120)
        margins: 12
        verticalPadding: 8
        transformOrigin: Item.Top
        enter: Transition {
            NumberAnimation { property: "scale"; from: 0.6; to: 1; easing.type: Easing.OutQuint; duration: 220 }
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 120 }
        }
        exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 120 } }
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.delegateModel
            currentIndex: control.highlightedIndex
            highlightMoveDuration: 0
        }
        background: GlassPanel { radius: 26; blur: 40 }
    }
}
