// Shown when content cannot be loaded; the provider gives a fixed sentence. In a card, which can give
// one of any length, it stays between the title and the buttons.
import QtQuick

Item {
    id: errorState

    property real unit: 1
    property string text
    // CardProvider's `sentence`; null for other content.
    property var room: null

    Accessible.role: Accessible.StaticText
    Accessible.name: errorState.text

    Text {
        id: sentence
        anchors.centerIn: parent
        // In the middle, or as near to it as there is room.
        anchors.verticalCenterOffset: {
            if (!errorState.room)
                return 0;
            const tall = sentence.lineCount * errorState.room.line;
            const middle = (errorState.height - tall) / 2;
            const lowest = errorState.height - errorState.room.bottom - tall;
            return Math.max(errorState.room.top, Math.min(middle, lowest)) - middle;
        }
        width: parent.width - 64 * errorState.unit
        horizontalAlignment: Text.AlignHCenter
        wrapMode: errorState.room ? Text.Wrap : Text.WordWrap
        maximumLineCount: errorState.room ? errorState.room.lines : 1000
        lineHeightMode: errorState.room ? Text.FixedHeight : Text.ProportionalHeight
        lineHeight: errorState.room ? errorState.room.line : 1
        elide: errorState.room ? Text.ElideRight : Text.ElideNone
        textFormat: Text.PlainText
        color: "#ffffff"
        font.pixelSize: errorState.room ? errorState.room.text : 30 * errorState.unit
        text: errorState.text
    }
}
