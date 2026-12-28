// One row of a card: a label and its value, as in SensorView.
import QtQuick

Item {
    id: row

    // The provider's map for this item.
    property var entry
    property var metrics

    height: row.metrics.row

    Accessible.role: Accessible.ListItem
    Accessible.name: row.entry.spoken

    Text {
        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width * 0.55
        textFormat: Text.PlainText
        elide: Text.ElideRight
        color: "#c8ffffff"
        font.pixelSize: row.metrics.text
        text: row.entry.label
    }

    Text {
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width * 0.45
        horizontalAlignment: Text.AlignRight
        textFormat: Text.PlainText
        elide: Text.ElideLeft
        color: "#ffffff"
        font.pixelSize: row.metrics.text
        font.bold: true
        text: row.entry.value + (row.entry.unit.length > 0 ? " " + row.entry.unit : "")
    }
}
