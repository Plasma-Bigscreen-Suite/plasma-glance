// A card that compares things: a row with their names, then one row for each fact about them, one page of
// facts at a time.
pragma ComponentBehavior: Bound
import QtQuick

CardPage {
    id: view

    Column {
        objectName: "rows"
        width: parent.width
        spacing: view.metrics.spacing ?? 0

        CardTableRow {
            width: parent.width
            visible: rows.count > 0
            metrics: view.metrics
            values: view.metrics.heads ?? []
            // The rows below say it with every value.
            Accessible.ignored: true
        }

        Repeater {
            id: rows
            model: view.provider ? view.provider.items : []

            delegate: CardTableRow {
                id: row

                required property var modelData
                required property int index
                // The label and the values, as they fit.
                readonly property var cells: view.metrics.cells?.[row.index] ?? [row.modelData.label, ...row.modelData.values]

                width: parent.width
                metrics: view.metrics
                label: row.cells[0]
                values: row.cells.slice(1)
                filled: true

                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.spoken
            }
        }
    }
}
