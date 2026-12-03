import QtQuick

// One lyric line: the Japanese text with readings stacked above the kanji
// (ruby), its meaning underneath when it is the line being sung, and a coral
// marker for that line. The lyrics column owns the width; this item only
// measures itself, so lines of different lengths and wrapped lines all sit
// correctly.
Item {
    id: root

    property var line: ({})
    property int number: 0
    property bool current: false
    property bool past: false

    readonly property var runs: line && line.runs ? line.runs : []
    readonly property string gloss: line && line.gloss ? line.gloss : ""

    width: parent ? parent.width : 0
    implicitHeight: body.height + (glossText.visible ? glossText.height + 8 : 0)

    Rectangle {
        id: marker
        x: 0
        y: 7
        width: 3
        height: Math.max(0, body.height - 14)
        color: theme.accent
        opacity: root.current ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
    }

    Flow {
        id: body
        x: 26
        width: Math.max(0, root.width - 26)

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
                    font.pixelSize: 12
                    color: theme.accent
                    opacity: root.current ? 0.95 : 0.4
                    Behavior on opacity { NumberAnimation { duration: 220 } }
                }

                Text {
                    id: lyricText
                    anchors.top: readingText.bottom
                    text: modelData.text
                    font.family: theme.serif
                    font.pixelSize: 29
                    color: theme.ink
                    opacity: root.current ? 1 : root.past ? 0.34 : 0.68
                    Behavior on opacity { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
                }
            }
        }
    }

    Text {
        id: glossText
        visible: root.current && root.gloss.length > 0
        x: 26
        y: body.height + 6
        width: Math.max(0, root.width - 26)
        text: root.gloss
        color: theme.muted
        font.family: theme.sans
        font.pixelSize: 13
        lineHeight: 1.15
        wrapMode: Text.Wrap
    }

    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: backend.goToLine(root.number, true)
        // Lines scroll with the wheel like the rest of the lyrics do.
        onWheel: (wheel) => { wheel.accepted = false }
    }
}
