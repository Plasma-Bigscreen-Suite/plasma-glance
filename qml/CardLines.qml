// A text of several lines on a card, as high as cardfit.h counts them: a Text alone grows by a pixel or
// more when a line of its font is higher than the line height.
import QtQuick

Item {
    id: lines

    property alias text: content.text
    property alias color: content.color
    property alias pixelSize: content.font.pixelSize
    property alias lineHeight: content.lineHeight
    property alias most: content.maximumLineCount
    property alias align: content.horizontalAlignment

    height: content.lineCount * content.lineHeight
    visible: content.text.length > 0

    Text {
        id: content
        width: parent.width
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        elide: Text.ElideRight
        lineHeightMode: Text.FixedHeight

        // What holds it says it.
        Accessible.ignored: true
    }
}
