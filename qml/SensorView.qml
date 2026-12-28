// A sensor card: a title and up to eight label / value rows. A card of up to six rows looks the same.
pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: view

    property var provider
    // The text_scale setting.
    property real textScale: 1
    readonly property real unit: Math.min(width / 540, 1.6)

    Accessible.role: Accessible.Pane
    Accessible.name: view.provider ? (view.provider.spokenTitle ?? view.provider.title) : ""
    Accessible.focusable: view.provider ? (view.provider.pageFocused ?? false) : false
    Accessible.focused: view.provider ? (view.provider.pageFocused ?? false) : false

    Column {
        anchors.fill: parent
        anchors.margins: 28 * view.unit
        spacing: 12 * view.unit

        Text {
            width: parent.width
            textFormat: Text.PlainText
            maximumLineCount: 1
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
                readonly property string reading: row.modelData.value + (row.modelData.unit.length > 0 ? " " + row.modelData.unit : "")

                width: parent.width
                height: 44 * view.unit

                Accessible.role: Accessible.ListItem
                Accessible.name: row.modelData.spoken ?? row.modelData.label + ": " + row.reading

                Text {
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width * 0.55
                    textFormat: Text.PlainText
                    maximumLineCount: 1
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
                    maximumLineCount: 1
                    elide: Text.ElideLeft
                    color: "#ffffff"
                    font.pixelSize: 26 * view.unit * view.textScale
                    font.bold: true
                    text: row.reading
                }
            }
        }
    }
}
