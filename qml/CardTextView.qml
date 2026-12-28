// A card of paragraphs, one page of them at a time. Also a card that is not ready: its title and
// buttons, around the sentence ErrorState shows.
pragma ComponentBehavior: Bound
import QtQuick

CardPage {
    id: view

    Column {
        width: parent.width
        spacing: view.metrics.spacing ?? 0

        Repeater {
            model: view.provider ? view.provider.items : []

            delegate: CardLines {
                id: paragraph

                required property var modelData

                width: parent.width
                most: view.metrics.rowLines
                lineHeight: view.metrics.textLine
                color: "#d8ffffff"
                pixelSize: view.metrics.text
                text: paragraph.modelData.label

                Accessible.role: Accessible.StaticText
                Accessible.name: paragraph.modelData.spoken
            }
        }
    }
}
