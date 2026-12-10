// The quick menu: a side panel with a title, what plays, a grid of wide tiles and a footer. Sizes
// come from the provider (core/geometry); the focused tile is filled white with a thick outline, so
// it reads from across the room without relying on colour. Shows only what the provider exposes.
pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: view

    property var provider
    // The text_scale setting.
    property real textScale: 1
    readonly property var metrics: view.provider ? view.provider.metrics : ({})
    readonly property real unit: view.provider ? view.metrics.scale : 1

    Column {
        id: header
        x: view.metrics.padding
        y: view.metrics.padding
        width: view.width - 2 * view.metrics.padding
        height: view.metrics.headerHeight
        spacing: 6 * view.unit

        Text {
            width: parent.width
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: "#ffffff"
            font.pixelSize: 36 * view.unit * view.textScale
            font.bold: true
            text: view.provider ? view.provider.title : ""
        }

        Text {
            width: parent.width
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: "#c8ffffff"
            font.pixelSize: 24 * view.unit * view.textScale
            text: view.provider ? view.provider.nowPlaying : ""
        }
    }

    Grid {
        id: grid
        objectName: "tiles"
        x: view.metrics.padding
        y: header.y + header.height + view.metrics.spacing
        columns: view.metrics.columns
        spacing: view.metrics.gap

        Repeater {
            model: view.provider ? view.provider.tiles : []

            delegate: Rectangle {
                id: tile

                required property var modelData
                required property int index
                readonly property bool hasFocus: view.provider.focusIndex === tile.index
                readonly property color ink: tile.hasFocus ? "#101418" : "#ffffff"

                width: view.metrics.tileWidth
                height: view.metrics.tileHeight
                radius: 14 * view.unit
                color: tile.hasFocus ? "#ffffff" : "#24ffffff"
                border.width: tile.hasFocus ? 6 * view.unit : 2 * view.unit
                border.color: tile.hasFocus ? "#3daee9" : "#38ffffff"

                Row {
                    anchors.fill: parent
                    anchors.leftMargin: 22 * view.unit
                    anchors.rightMargin: 18 * view.unit
                    spacing: 18 * view.unit
                    opacity: tile.modelData.enabled ? 1 : 0.45

                    Image {
                        id: icon
                        anchors.verticalCenter: parent.verticalCenter
                        width: 48 * view.unit
                        height: width
                        sourceSize: Qt.size(width, height)
                        source: "image://icon/" + tile.modelData.icon + (tile.hasFocus ? "@101418" : "@ffffff")
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - icon.width - 2 * parent.spacing - marker.width
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: tile.ink
                        // Fonts differ between systems: shrink a long label before eliding it.
                        fontSizeMode: Text.HorizontalFit
                        minimumPixelSize: 20 * view.unit * view.textScale
                        font.pixelSize: 28 * view.unit * view.textScale
                        font.bold: tile.hasFocus
                        text: tile.modelData.label
                    }

                    // A group opens a second level; the application in front has a dot.
                    Text {
                        id: marker
                        anchors.verticalCenter: parent.verticalCenter
                        width: 24 * view.unit
                        horizontalAlignment: Text.AlignRight
                        textFormat: Text.PlainText
                        color: tile.ink
                        font.pixelSize: 32 * view.unit * view.textScale
                        font.bold: true
                        text: tile.modelData.group ? "›" : (tile.modelData.active ? "•" : "")
                    }
                }
            }
        }
    }

    // More tiles above or below the rows on the page (a long second level).
    Text {
        anchors.right: parent.right
        anchors.rightMargin: view.metrics.padding / 3
        y: grid.y - height / 2
        visible: view.provider ? view.provider.moreAbove : false
        textFormat: Text.PlainText
        color: "#ffffff"
        font.pixelSize: 22 * view.unit
        text: "▲"
    }

    Text {
        anchors.right: parent.right
        anchors.rightMargin: view.metrics.padding / 3
        y: grid.y + grid.height - height / 2
        visible: view.provider ? view.provider.moreBelow : false
        textFormat: Text.PlainText
        color: "#ffffff"
        font.pixelSize: 22 * view.unit
        text: "▼"
    }

    Text {
        objectName: "hint"
        x: view.metrics.padding
        width: view.width - 2 * view.metrics.padding
        height: view.metrics.footerHeight
        anchors.bottom: parent.bottom
        anchors.bottomMargin: view.metrics.padding
        verticalAlignment: Text.AlignBottom
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
        maximumLineCount: 2
        elide: Text.ElideRight
        color: "#ffffff"
        font.pixelSize: 24 * view.unit * view.textScale
        text: view.provider ? view.provider.hint : ""
    }
}
