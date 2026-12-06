// A notification: icon, title and an optional message, readable from the sofa.
import QtQuick

Item {
    id: view

    property var provider
    // The text_scale setting.
    property real textScale: 1
    readonly property real unit: height > 0 ? Math.min(width / 540, 1.6) * 1.0 : 1

    Row {
        anchors.fill: parent
        anchors.margins: 28 * view.unit
        spacing: 24 * view.unit

        Image {
            id: icon
            visible: view.provider.icon.length > 0
            width: visible ? 64 * view.unit : 0
            height: width
            sourceSize: Qt.size(width, height)
            source: visible ? "image://icon/" + view.provider.icon : ""
        }

        Column {
            width: parent.width - icon.width - (icon.visible ? parent.spacing : 0)
            spacing: 10 * view.unit

            Text {
                width: parent.width
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: "#ffffff"
                font.pixelSize: 34 * view.unit * view.textScale
                font.bold: true
                text: view.provider.title
            }

            Text {
                width: parent.width
                visible: text.length > 0
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                elide: Text.ElideRight
                color: "#d8ffffff"
                font.pixelSize: 26 * view.unit * view.textScale
                text: view.provider.message
            }
        }
    }
}
