// A card of posters, one page of them at a time: every tile has its picture over its texts, or its texts
// alone.
pragma ComponentBehavior: Bound
import QtQuick

CardPage {
    id: view

    Grid {
        objectName: "tiles"
        readonly property int across: columns * ((view.metrics.tileWidth ?? 0) + spacing) - spacing
        // In the middle; the last page starts where the others do.
        x: Math.floor((parent.width - across) / 2)
        columns: view.metrics.tileColumns ?? 1
        spacing: view.metrics.spacing ?? 0

        Repeater {
            model: view.provider ? view.provider.items : []

            delegate: CardTile {
                required property var modelData
                required property int index

                entry: modelData
                metrics: view.metrics
                picture: view.provider ? (view.provider.pictures[index] ?? "") : ""
                hasFocus: view.provider !== null && modelData.target >= 0 && modelData.target === view.provider.focusIndex
            }
        }
    }
}
