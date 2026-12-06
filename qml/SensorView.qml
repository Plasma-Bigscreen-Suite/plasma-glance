// A sensor card: a title and up to eight label / value rows.
pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: view

    property var provider
    // The text_scale setting.
    property real textScale: 1
    readonly property real unit: Math.min(width / 540, 1.6)

    Column {
        anchors.fill: parent
        anchors.margins: 28 * view.unit
        spacing: 12 * view.unit

        Text {
            width: parent.width
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: "#ffffff"
            font.pixelSize: 32 * view.unit * view.textScale
            font.bold: true
            text: view.provider.title
        }

        Repeater {
            model: view.provider.items

            delegate: Item {
                id: row

                required property var modelData

                width: parent.width
                height: 44 * view.unit

                Text {
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width * 0.55
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: "#c8ffffff"
                    font.pixelSize: 26 * view.unit * view.textScale
                    text: row.modelData.label
                }

                Text {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width * 0.45
                    horizontalAlignment: Text.AlignRight
                    textFormat: Text.PlainText
                    elide: Text.ElideLeft
                    color: "#ffffff"
                    font.pixelSize: 26 * view.unit * view.textScale
                    font.bold: true
                    text: row.modelData.value + (row.modelData.unit.length > 0 ? " " + row.modelData.unit : "")
                }
            }
        }
    }
}
