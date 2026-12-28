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

            delegate: Text {
                id: paragraph

                required property var modelData

                width: parent.width
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                maximumLineCount: view.metrics.rowLines
                elide: Text.ElideRight
                lineHeightMode: Text.FixedHeight
                lineHeight: view.metrics.textLine
                color: "#d8ffffff"
                font.pixelSize: view.metrics.text
                text: paragraph.modelData.label

                Accessible.role: Accessible.StaticText
                Accessible.name: paragraph.modelData.spoken
            }
        }
    }
}
