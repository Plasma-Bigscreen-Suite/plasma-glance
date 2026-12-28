// A card of rows (labels with values, a list, steps), one page of them at a time.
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

            delegate: CardRow {
                required property var modelData

                width: parent.width
                entry: modelData
                metrics: view.metrics
                hasFocus: modelData.target >= 0 && modelData.target === view.provider.focusIndex
            }
        }
    }
}
