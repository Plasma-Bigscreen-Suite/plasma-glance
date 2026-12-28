// A card of numbers as bars, one page of them at a time: the label, a bar as long as the number is large,
// and the number itself with its sign. The bars of negative numbers have another colour.
pragma ComponentBehavior: Bound
import QtQuick

CardPage {
    id: view

    Column {
        objectName: "rows"
        width: parent.width
        spacing: view.metrics.spacing ?? 0

        Repeater {
            model: view.provider ? view.provider.items : []

            delegate: Item {
                id: row

                required property var modelData
                required property int index

                width: parent.width
                height: view.metrics.textLine + 2 * view.metrics.rowInsetY

                Accessible.role: Accessible.ListItem
                Accessible.name: row.modelData.spoken

                Text {
                    width: view.metrics.labelWidth
                    height: parent.height
                    verticalAlignment: Text.AlignVCenter
                    textFormat: Text.PlainText
                    maximumLineCount: 1
                    elide: Text.ElideRight
                    color: "#c8ffffff"
                    font.pixelSize: view.metrics.text
                    text: row.modelData.label

                    Accessible.ignored: true
                }

                Rectangle {
                    objectName: "track"
                    x: view.metrics.labelWidth + view.metrics.cellGap
                    anchors.verticalCenter: parent.verticalCenter
                    width: view.metrics.barWidth
                    height: Math.round(view.metrics.textLine / 2)
                    radius: 4 * view.metrics.unit
                    color: "#14ffffff"

                    Rectangle {
                        objectName: "bar"
                        visible: row.modelData.fraction > 0
                        // A small number still shows.
                        width: Math.max(Math.min(parent.width, 2 * view.metrics.unit), row.modelData.fraction * parent.width)
                        height: parent.height
                        radius: Math.min(parent.radius, width / 2)
                        color: row.modelData.negative ? "#d9660f" : "#2f96d0"
                    }
                }

                Text {
                    objectName: "number"
                    anchors.right: parent.right
                    width: view.metrics.cellWidth
                    height: parent.height
                    horizontalAlignment: Text.AlignRight
                    verticalAlignment: Text.AlignVCenter
                    textFormat: Text.PlainText
                    maximumLineCount: 1
                    elide: Text.ElideRight
                    color: "#ffffff"
                    font.pixelSize: view.metrics.text
                    font.bold: true
                    text: (view.metrics.cells?.[row.index]?.[0] ?? row.modelData.value) + (row.modelData.unit.length > 0 ? " " + row.modelData.unit : "")

                    Accessible.ignored: true
                }
            }
        }
    }
}
