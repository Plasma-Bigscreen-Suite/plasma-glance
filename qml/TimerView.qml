// A timer: its label, the time left in large digits ("Done" at the end) and a progress bar.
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

    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.verticalCenter: parent.verticalCenter
        textFormat: Text.PlainText
        color: "#ffffff"
        font.pixelSize: 180 * view.unit * view.textScale
        font.bold: true
        text: view.provider ? view.provider.text : ""
    }

    Rectangle {
        id: track
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 48 * view.unit
        height: 18 * view.unit
        radius: height / 2
        color: "#33ffffff"

        Rectangle {
            width: track.width * (view.provider ? view.provider.progress : 0)
            height: track.height
            radius: track.radius
            color: "#3daee9"
        }
    }
}
