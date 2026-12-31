// One poster of a card: its picture, whole, over the label and the detail. Without a picture, or before
// it came, the texts are in the middle of the tile. One the remote can choose looks like a row that is.
import QtQuick

Rectangle {
    id: tile

    // The provider's map for this item, and its sizes.
    property var entry
    property var metrics
    // The source of the picture; empty when there is none.
    property string picture
    property bool hasFocus: false
    readonly property bool chosen: tile.entry.target >= 0
    readonly property bool pictured: tile.picture.length > 0
    readonly property real inset: tile.metrics.tileInset

    width: tile.metrics.tileWidth
    height: tile.metrics.tileHeight
    radius: 14 * tile.metrics.unit
    color: tile.hasFocus ? "#ffffff" : (tile.chosen ? "#24ffffff" : "transparent")
    border.width: tile.chosen ? (tile.hasFocus ? 6 : 2) * tile.metrics.unit : 0
    border.color: tile.hasFocus ? "#3daee9" : "#38ffffff"

    Accessible.role: Accessible.ListItem
    Accessible.name: tile.entry.spoken
    Accessible.focusable: tile.chosen
    Accessible.focused: tile.hasFocus

    Image {
        objectName: "picture"
        x: tile.inset
        y: tile.inset
        width: tile.width - 2 * tile.inset
        height: tile.metrics.pictureHeight
        visible: tile.pictured
        asynchronous: true
        // It is kept by the provider, for as long as the card is there.
        cache: false
        fillMode: Image.PreserveAspectFit
        sourceSize: Qt.size(width, height)
        source: tile.picture

        // The label says what it is.
        Accessible.ignored: true
    }

    Column {
        id: texts
        x: tile.inset
        y: tile.pictured ? tile.inset + tile.metrics.pictureHeight + tile.metrics.tileGap : Math.floor((tile.height - height) / 2)
        width: tile.width - 2 * tile.inset

        CardLines {
            width: parent.width
            align: Text.AlignHCenter
            most: tile.pictured ? tile.metrics.labelLines : tile.metrics.plainLines
            lineHeight: tile.metrics.smallLine
            color: tile.hasFocus ? "#101418" : "#ffffff"
            pixelSize: tile.metrics.smallText
            text: tile.entry.label
        }

        Text {
            width: parent.width
            height: tile.metrics.smallLine
            visible: text.length > 0
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            textFormat: Text.PlainText
            maximumLineCount: 1
            elide: Text.ElideRight
            color: tile.hasFocus ? "#101418" : "#c8ffffff"
            font.pixelSize: tile.metrics.smallText
            text: tile.entry.detail

            Accessible.ignored: true
        }
    }
}
