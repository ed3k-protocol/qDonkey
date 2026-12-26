import QtQuick

// the networks a file is on, as on the desktop: "ed2k", "kad", "ed3k", "torrent", "usenet", "hoster", "web"
Row {
    id: icons
    property var networks: []
    property int size: 16

    function nameOf(network) {
        switch (network) {
        case "ed2k": return "eD2K"
        case "kad": return "Kad"
        case "torrent": return "BitTorrent"
        case "usenet": return "Usenet"
        case "hoster": return qsTr("Hoster")
        case "web": return "Web"
        default: return "ed3k"
        }
    }

    spacing: 3
    Repeater {
        // eD2K and its Kad share the blue globe: shown once
        model: icons.networks.filter(n => n !== "kad" || icons.networks.indexOf("ed2k") < 0)
        Image {
            required property string modelData
            width: icons.size
            height: icons.size
            source: "qrc:/nets/" + modelData + ".png"
            // a 16 px original stays sharp instead of blurred
            smooth: implicitWidth > 16
            mipmap: implicitWidth > 16
            Accessible.role: Accessible.Graphic
            Accessible.name: icons.nameOf(modelData)
        }
    }
}
