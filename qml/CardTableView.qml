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
            values: view.provider ? view.provider.columns : []
            // The rows below say it with every value.
            Accessible.ignored: true
        }

        Repeater {
            id: rows
            model: view.provider ? view.provider.items : []

            delegate: CardTableRow {
                required property var modelData

                width: parent.width
                metrics: view.metrics
                label: modelData.label
                values: modelData.values
                filled: true

                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.spoken
            }
        }
    }
}
