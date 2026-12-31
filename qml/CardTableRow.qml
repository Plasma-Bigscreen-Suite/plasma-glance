// One row of a comparison: a label and a cell for each column, as high as its highest text.
pragma ComponentBehavior: Bound
import QtQuick

Rectangle {
    id: row

    property var metrics
    property string label
    property var values: []
    // A faint field, so the eye finds the way across.
    property bool filled: false

    height: cells.childrenRect.height + 2 * (row.metrics.rowInsetY ?? 0)
    radius: 14 * (row.metrics.unit ?? 1)
    color: row.filled ? "#14ffffff" : "transparent"

    Item {
        id: cells
        x: row.metrics.rowInsetX ?? 0
        y: row.metrics.rowInsetY ?? 0

        CardLines {
            width: row.metrics.labelWidth ?? 0
            most: row.metrics.rowLines ?? 1
            lineHeight: row.metrics.smallLine ?? 1
            color: "#c8ffffff"
            pixelSize: row.metrics.cellText ?? 1
            text: row.label
        }

        Repeater {
            model: row.values

            delegate: CardLines {
                id: cell

                required property string modelData
                required property int index

                x: row.metrics.labelWidth + row.metrics.cellGap + cell.index * (row.metrics.cellWidth + row.metrics.cellGap)
                width: row.metrics.cellWidth
                most: row.metrics.rowLines
                lineHeight: row.metrics.smallLine
                color: "#ffffff"
                pixelSize: row.metrics.cellText
                text: cell.modelData
            }
        }
    }
}
