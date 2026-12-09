// The weather: the current conditions large, the next hours in a row below.
pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: view

    property var provider
    // The text_scale setting.
    property real textScale: 1
    readonly property real unit: Math.min(width / 960, height / 540)

    Text {
        id: title
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 40 * view.unit
        textFormat: Text.PlainText
        elide: Text.ElideRight
        color: "#ffffff"
        font.pixelSize: 40 * view.unit * view.textScale
        font.bold: true
        text: view.provider ? view.provider.title : ""
    }

    Row {
        anchors.left: parent.left
        anchors.leftMargin: 40 * view.unit
        anchors.top: title.bottom
        anchors.topMargin: 24 * view.unit
        spacing: 32 * view.unit

        Image {
            width: 160 * view.unit
            height: width
            sourceSize: Qt.size(width, height)
            source: view.provider ? "image://icon/" + view.provider.icon : ""
        }

        Column {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4 * view.unit

            Text {
                textFormat: Text.PlainText
                color: "#ffffff"
                font.pixelSize: 96 * view.unit * view.textScale
                font.bold: true
                text: view.provider ? view.provider.temperature : ""
            }

            Text {
                width: view.width - 312 * view.unit
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: "#d8ffffff"
                font.pixelSize: 36 * view.unit * view.textScale
                text: view.provider ? view.provider.condition : ""
            }
        }
    }

    Row {
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 40 * view.unit
        spacing: 8 * view.unit

        Repeater {
            model: view.provider ? view.provider.hours : []

            delegate: Rectangle {
                id: hour

                required property var modelData

                width: 102 * view.unit
                height: column.height + 20 * view.unit
                radius: 12 * view.unit
                // A light backing, so that dark cloud icons read on the dark card.
                color: "#26ffffff"

                Column {
                    id: column
                    anchors.centerIn: parent
                    width: parent.width
                    spacing: 6 * view.unit

                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        textFormat: Text.PlainText
                        color: "#c8ffffff"
                        font.pixelSize: 24 * view.unit * view.textScale
                        text: hour.modelData.time
                    }

                    Image {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 56 * view.unit
                        height: width
                        sourceSize: Qt.size(width, height)
                        source: "image://icon/" + hour.modelData.icon
                    }

                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: "#ffffff"
                        font.pixelSize: 26 * view.unit * view.textScale
                        font.bold: true
                        text: hour.modelData.temperature
                    }
                }
            }
        }
    }
}
