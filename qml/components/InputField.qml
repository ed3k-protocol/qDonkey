import QtQuick
import QtQuick.Controls

// the phone's text field, with a word selected by touch
TextField {
    id: field
    TouchSelection { editor: field }
}
