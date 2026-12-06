// A video: one VideoOutput whose sink the provider's player fills.
import QtQuick
import QtMultimedia

Item {
    id: view

    property var provider
    // The text_scale setting.
    property real textScale: 1

    onProviderChanged: if (view.provider) view.provider.sink = output.videoSink

    VideoOutput {
        id: output
        anchors.fill: parent
        fillMode: VideoOutput.PreserveAspectFit
    }
}
