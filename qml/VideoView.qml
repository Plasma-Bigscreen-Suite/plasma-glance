// A video: one VideoOutput whose sink the provider's player fills, and the remote's playback bar
// (paused or playing, where it is, how long it is) while the provider shows it.
import QtQuick
import QtMultimedia

Item {
    id: view

    property var provider
    // The text_scale setting.
    property real textScale: 1
    readonly property real unit: Math.min(width / 1920, height / 1080)

    onProviderChanged: if (view.provider) view.provider.sink = output.videoSink

    VideoOutput {
        id: output
        anchors.fill: parent
        fillMode: VideoOutput.PreserveAspectFit
    }

    Rectangle {
        id: bar
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 54 * view.unit
        height: 112 * view.unit
        radius: 20 * view.unit
        color: "#e6101418"
        visible: view.provider ? view.provider.controlsVisible : false

        Row {
            anchors.fill: parent
            anchors.margins: 24 * view.unit
            spacing: 24 * view.unit

            Image {
                id: playState
                anchors.verticalCenter: parent.verticalCenter
                width: 64 * view.unit
                height: width
                sourceSize: Qt.size(width, height)
                source: view.provider ? "image://icon/" + view.provider.stateIcon + "@ffffff" : ""
            }

            Text {
                id: times
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                color: "#ffffff"
                font.pixelSize: 34 * view.unit * view.textScale
                font.bold: true
                text: view.provider ? view.provider.timeText : ""
            }

            Rectangle {
                id: track
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - playState.width - times.width - 2 * parent.spacing
                height: 14 * view.unit
                radius: height / 2
                color: "#40ffffff"

                Rectangle {
                    width: track.width * (view.provider ? view.provider.progress : 0)
                    height: track.height
                    radius: track.radius
                    color: "#3daee9"
                }
            }
        }
    }
}
