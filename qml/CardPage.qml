// What every card Home Assistant composed has around its items: the title and the summary above, the
// buttons and the page below. Sizes and numbers of lines come from the provider (cardfit.h).
import QtQuick

Item {
    id: page

    property var provider
    // The text_scale setting; the provider's sizes already follow it.
    property real textScale: 1
    readonly property var metrics: page.provider ? page.provider.metrics : ({})
    default property alias content: body.data

    Accessible.role: Accessible.Pane
    Accessible.name: page.provider ? page.provider.spokenTitle : ""
    Accessible.focusable: page.provider ? page.provider.pageFocused : false
    Accessible.focused: page.provider ? page.provider.pageFocused : false

    Item {
        anchors.fill: parent
        anchors.margins: page.metrics.margin ?? 0
        visible: page.provider ? true : false

        Text {
            id: title
            width: parent.width
            height: page.metrics.titleLine ?? 0
            textFormat: Text.PlainText
            maximumLineCount: 1
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
            color: "#ffffff"
            font.pixelSize: page.metrics.titleText ?? 1
            font.bold: true
            text: page.provider ? page.provider.title : ""
        }

        CardLines {
            id: summary
            anchors.top: title.bottom
            anchors.topMargin: page.metrics.spacing ?? 0
            width: parent.width
            most: Math.max(1, page.metrics.summaryLines ?? 1)
            lineHeight: page.metrics.textLine ?? 1
            color: "#d8ffffff"
            pixelSize: page.metrics.text ?? 1
            text: page.provider ? page.provider.summary : ""
        }

        Item {
            id: body
            anchors.top: summary.visible ? summary.bottom : title.bottom
            anchors.topMargin: page.metrics.spacing ?? 0
            anchors.bottom: footer.top
            width: parent.width
        }

        CardFooter {
            id: footer
            anchors.bottom: parent.bottom
            width: parent.width
            provider: page.provider
            metrics: page.metrics
        }
    }
}
