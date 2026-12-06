// Shown when content cannot be loaded; the provider gives a fixed sentence.
import QtQuick

Item {
    id: errorState

    property real unit: 1
    property string text

    Text {
        anchors.centerIn: parent
        width: parent.width - 64 * errorState.unit
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        textFormat: Text.PlainText
        color: "#ffffff"
        font.pixelSize: 30 * errorState.unit
        text: errorState.text
    }
}
