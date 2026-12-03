import QtQuick

// One lyric line in the KTV view: the Japanese text with readings stacked above
// the kanji, a coral marker when it is the line being sung, and its meaning
// underneath. Size and emphasis are properties, so the same component draws the
// line being sung and the one after it.
Item {
    id: root

    property var line: ({})
    property int number: -1
    property int textSize: 34
    property bool highlighted: false
    property bool marker: false
    property bool showGloss: false

    readonly property var runs: line && line.runs ? line.runs : []
    readonly property string gloss: line && line.gloss ? line.gloss : ""
    readonly property int readingSize: Math.max(10, Math.round(textSize * 0.4))
    readonly property int glossSize: Math.max(11, Math.round(textSize * 0.33))
    readonly property int inset: Math.round(textSize * 0.55)

    width: parent ? parent.width : 0
    implicitHeight: body.height + (glossText.visible ? glossText.height + Math.round(textSize * 0.25) : 0)

    Rectangle {
        id: markerBar
        x: 0
        y: 4
        width: Math.max(2, Math.round(textSize * 0.08))
        height: Math.max(0, body.height - 8)
        color: theme.accent
        opacity: root.marker && root.highlighted ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 200 } }
    }

    Flow {
        id: body
        x: root.inset
        width: Math.max(0, root.width - root.inset)

        Repeater {
            model: root.runs

            delegate: Item {
                width: Math.max(readingText.implicitWidth, lyricText.implicitWidth)
                height: readingText.height + lyricText.height

                Text {
                    id: readingText
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: modelData.reading && modelData.reading.length > 0 ? modelData.reading : "\u3000"
                    font.family: theme.sans
                    font.pixelSize: root.readingSize
                    color: theme.accent
                    opacity: root.highlighted ? 0.95 : 0.35
                    Behavior on opacity { NumberAnimation { duration: 200 } }
                }

                Text {
                    id: lyricText
                    anchors.top: readingText.bottom
                    text: modelData.text
                    font.family: theme.serif
                    font.pixelSize: root.textSize
                    color: theme.ink
                    opacity: root.highlighted ? 1 : 0.44
                    Behavior on opacity { NumberAnimation { duration: 200 } }
                }
            }
        }
    }

    Text {
        id: glossText
        visible: root.showGloss && root.highlighted && root.gloss.length > 0
        x: root.inset
        y: body.height + Math.round(root.textSize * 0.2)
        width: Math.max(0, root.width - root.inset)
        text: root.gloss
        color: theme.muted
        font.family: theme.sans
        font.pixelSize: root.glossSize
        lineHeight: 1.15
        wrapMode: Text.Wrap
    }

    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: if (root.number >= 0) backend.goToLine(root.number, true)
    }
}
