import QtQuick
import QtQuick.Controls
import qDonkey

// a message with the finds marked, in place of its plain label. A label of its own: switching the
// plain one's textFormat would read the peer's text as markup for a moment. Here it is always escaped
Label {
    required property FindBar find
    required property string plain
    required property string key
    visible: text.length > 0
    textFormat: Text.RichText
    text: find.needle.length > 0 ? Fmt.marked(plain, find.needle, key === find.currentKey) : ""
    wrapMode: Text.Wrap
}
