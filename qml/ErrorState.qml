// Shown when content cannot be loaded; the provider gives a fixed sentence.
import QtQuick

Item {
    id: state

    property real unit: 1
    property string text

    Text {
        anchors.centerIn: parent
        width: parent.width - 64 * state.unit
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        textFormat: Text.PlainText
        color: "#ffffff"
        font.pixelSize: 30 * state.unit
        text: state.text
    }
}
