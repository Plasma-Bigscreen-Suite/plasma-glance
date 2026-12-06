// A camera: the picture of whichever source works, and its name along the bottom.
import QtQuick
import QtMultimedia

Item {
    id: view

    property var provider
    // The text_scale setting.
    property real textScale: 1
    readonly property real unit: Math.min(width / 540, 1.6)

    onProviderChanged: if (view.provider) view.provider.sink = output.videoSink

    VideoOutput {
        id: output
        anchors.fill: parent
        fillMode: VideoOutput.PreserveAspectFit
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 48 * view.unit
        visible: title.text.length > 0
        color: "#99000000"

        Text {
            id: title
            anchors.fill: parent
            anchors.leftMargin: 20 * view.unit
            verticalAlignment: Text.AlignVCenter
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: "#ffffff"
            font.pixelSize: 24 * view.unit * view.textScale
            text: view.provider ? view.provider.title : ""
        }
    }
}
