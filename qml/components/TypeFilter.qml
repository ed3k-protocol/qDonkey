import QtQuick
import QtQuick.Controls
import qDonkey

// file type choice of Transfers, Search and Shared: same types, same order
ComboBox {
    id: box
    property string key: ""
    signal chosen(string key)

    textRole: "text"
    valueRole: "key"
    model: FileTypes.choices
    currentIndex: Math.max(0, FileTypes.choices.findIndex(c => c.key === key))
    onActivated: (i) => {
        box.chosen(FileTypes.choices[i].key)
        // the choice cut the binding: the property leads again
        box.currentIndex = Qt.binding(() => Math.max(0, FileTypes.choices.findIndex(c => c.key === box.key)))
    }
}
