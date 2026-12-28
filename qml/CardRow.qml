// One row of a card. A label and its value are drawn as in SensorView; the row of a list or a step has
// its label over the detail, and a step its number before them. A row the remote can choose looks like
// a tile of the quick menu, also in focus.
import QtQuick

Rectangle {
    id: row

    // The provider's map for this item, and its sizes.
    property var entry
    property var metrics
    property bool hasFocus: false
    readonly property bool tile: row.entry.target >= 0
    readonly property bool paired: row.entry.value.length > 0
    readonly property color ink: row.hasFocus ? "#101418" : "#ffffff"
    readonly property color softInk: row.hasFocus ? "#101418" : "#c8ffffff"

    height: texts.height + 2 * row.metrics.rowInsetY
    radius: 14 * row.metrics.unit
    color: row.hasFocus ? "#ffffff" : (row.tile ? "#24ffffff" : "transparent")
    border.width: row.tile ? (row.hasFocus ? 6 : 2) * row.metrics.unit : 0
    border.color: row.hasFocus ? "#3daee9" : "#38ffffff"

    Accessible.role: Accessible.ListItem
    Accessible.name: row.entry.spoken
    Accessible.focusable: row.tile
    Accessible.focused: row.hasFocus

    Text {
        x: row.metrics.rowInsetX
        y: row.metrics.rowInsetY
        visible: text.length > 0
        height: row.metrics.textLine
        verticalAlignment: Text.AlignVCenter
        textFormat: Text.PlainText
        color: "#ffffff"
        font.pixelSize: row.metrics.text
        font.bold: true
        text: row.entry.number
    }

    Column {
        id: texts
        x: row.metrics.rowInsetX + row.metrics.rowNumber
        y: row.metrics.rowInsetY
        width: (row.width - 2 * row.metrics.rowInsetX - row.metrics.rowNumber) * (row.paired ? 0.55 : 1)

        Text {
            width: parent.width
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            maximumLineCount: row.paired ? 1 : row.metrics.rowLines
            elide: Text.ElideRight
            lineHeightMode: Text.FixedHeight
            lineHeight: row.metrics.textLine
            color: row.paired ? row.softInk : row.ink
            font.pixelSize: row.metrics.text
            text: row.entry.label
        }

        Text {
            width: parent.width
            visible: text.length > 0
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            maximumLineCount: row.metrics.rowLines
            elide: Text.ElideRight
            lineHeightMode: Text.FixedHeight
            lineHeight: row.metrics.smallLine
            color: row.softInk
            font.pixelSize: row.metrics.smallText
            text: row.entry.detail
        }
    }

    Text {
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width * 0.45
        visible: row.paired
        horizontalAlignment: Text.AlignRight
        textFormat: Text.PlainText
        elide: Text.ElideLeft
        color: "#ffffff"
        font.pixelSize: row.metrics.text
        font.bold: true
        text: row.entry.value + (row.entry.unit.length > 0 ? " " + row.entry.unit : "")
    }
}
