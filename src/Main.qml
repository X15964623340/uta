import QtQuick
import QtQuick.Controls

// The window: a rail of songs, and a page of lyrics that stays in step with the
// music. Layout and keys only; the state lives in Backend.
ApplicationWindow {
    id: win
    width: 1060
    height: 720
    minimumWidth: 860
    minimumHeight: 540
    visible: true
    title: "Uta"
    color: theme.canvas
    Behavior on color { ColorAnimation { duration: 200 } }

    property string sheet: ""      // "", "help", "edit", "link"
    property int editing: 0

    // The page scales with the window, but never past the point where the
    // longest line would wrap.
    readonly property real ui: Math.max(0.72, Math.min(1.35, Math.min(width / 1060, height / 720)))
    // A tall, narrow window folds the song list away and gives the page the
    // whole width; the header then carries a one-line song switcher.
    readonly property bool compact: height > width * 1.05
    readonly property int railWidth: Math.round(272 * Math.max(0.76, Math.min(1.12, ui)))
    readonly property int railNow: compact ? 0 : railWidth
    readonly property real stageWidth: width - railNow - (compact ? 0 : 1)
    // Header and footer keep a comfortable measure; the lyric pair takes only
    // the width its longest line needs, so it stays centred on the page.
    readonly property int wide: Math.min(Math.round(stageWidth - 96 * ui), Math.round(860 * Math.min(1.4, Math.max(1, ui))))
    readonly property real railScale: Math.max(0.92, Math.min(1.2, ui))
    readonly property int widest: {
        var widest = 1
        for (var i = 0; i < backend.lines.length; ++i) {
            var runs = backend.lines[i].runs || []
            var units = 0
            for (var j = 0; j < runs.length; ++j)
                units += Math.max(runs[j].text.length, runs[j].reading.length * 0.45)
            widest = Math.max(widest, units)
        }
        return Math.ceil(widest)
    }
    readonly property int lyricSize: {
        var byHeight = Math.round(height * 0.056)
        var byWidth = Math.round((wide - 88) / Math.max(1, widest) * 0.94)
        var ceiling = height >= 1300 ? 76 : 64
        return Math.max(24, Math.min(ceiling, Math.min(byHeight, byWidth)))
    }
    readonly property int measure: Math.min(wide, widest * lyricSize + Math.round(lyricSize * 0.55) + 24)
    // Header, lyrics and footer share one left edge, so the page reads as a
    // single column however wide the window gets.
    readonly property int axis: Math.round((stageWidth - measure) / 2)
    readonly property int columnWidth: Math.min(wide, Math.round(stageWidth - axis - 40))

    property var helpRows: [
        { key: "Space", text: qsTr("Play or pause. With no audio, the next line.") },
        { key: "← →", text: qsTr("Previous or next line.") },
        { key: "↑ ↓", text: qsTr("Previous or next song.") },
        { key: "L", text: qsTr("Repeat the current line.") },
        { key: "P", text: qsTr("Read the current line aloud.") },
        { key: "T", text: qsTr("Listen to the song and align its lines.") },
        { key: "S", text: qsTr("Record this line and hear how it sounds.") },
        { key: "E", text: qsTr("Write the reading for this line.") },
        { key: "Ctrl L", text: qsTr("Open an audio or .lrc link.") },
        { key: "Ctrl V", text: qsTr("Open the link on the clipboard.") },
        { key: "D", text: qsTr("Light or dark.") },
        { key: "A", text: qsTr("Add readings to every line.") },
        { key: "R", text: qsTr("Read the folder again.") },
        { key: "?", text: qsTr("This list.") },
        { key: "Q", text: qsTr("Quit.") }
    ]

    function two(value) { return (value < 10 ? "0" : "") + value }
    function clock(ms) {
        var seconds = Math.max(0, Math.round(ms / 1000))
        return two(Math.floor(seconds / 60)) + ":" + two(seconds % 60)
    }

    function openEditor() {
        editing = backend.currentLine < 0 ? 0 : backend.currentLine
        editTextArea.text = backend.lineText(editing)
        glossArea.text = backend.lineGloss(editing)
        sheet = "edit"
    }

    function closeSheet() { sheet = "" }

    function openLink() {
        // A shared song usually arrives as a sentence plus a link; start from
        // whatever the clipboard holds so it is one Return away.
        linkField.text = backend.clipboardUrl()
        sheet = "link"
    }

    function submitLink() {
        if (backend.openUrl(linkField.text))
            closeSheet()
    }

    Shortcut { sequence: "Space"; context: Qt.ApplicationShortcut; enabled: win.sheet === ""; onActivated: backend.playPause() }
    Shortcut { sequence: "Left"; context: Qt.ApplicationShortcut; enabled: win.sheet === ""; onActivated: backend.stepLine(-1) }
    Shortcut { sequence: "Right"; context: Qt.ApplicationShortcut; enabled: win.sheet === ""; onActivated: backend.stepLine(1) }
    Shortcut { sequence: "Up"; context: Qt.ApplicationShortcut; enabled: win.sheet === ""; onActivated: backend.loadSong(backend.index - 1) }
    Shortcut { sequence: "Down"; context: Qt.ApplicationShortcut; enabled: win.sheet === ""; onActivated: backend.loadSong(backend.index + 1) }
    Shortcut { sequence: "L"; context: Qt.ApplicationShortcut; enabled: win.sheet === ""; onActivated: backend.toggleLoop() }
    Shortcut { sequence: "P"; context: Qt.ApplicationShortcut; enabled: win.sheet === ""; onActivated: backend.speakCurrent() }
    Shortcut { sequence: "T"; context: Qt.ApplicationShortcut; enabled: win.sheet === ""; onActivated: backend.alignSong() }
    Shortcut { sequence: "S"; context: Qt.ApplicationShortcut; enabled: win.sheet === ""; onActivated: backend.readAlong() }
    Shortcut { sequence: "E"; context: Qt.ApplicationShortcut; enabled: win.sheet === ""; onActivated: win.openEditor() }
    Shortcut { sequence: "Ctrl+L"; context: Qt.ApplicationShortcut; enabled: win.sheet === ""; onActivated: win.openLink() }
    Shortcut { sequence: "Ctrl+V"; context: Qt.ApplicationShortcut; enabled: win.sheet === ""; onActivated: backend.pasteClipboard() }
    Shortcut { sequence: "D"; context: Qt.ApplicationShortcut; enabled: win.sheet === ""; onActivated: theme.dark = !theme.dark }
    Shortcut { sequence: "A"; context: Qt.ApplicationShortcut; enabled: win.sheet === ""; onActivated: backend.annotateSong() }
    Shortcut { sequence: "R"; context: Qt.ApplicationShortcut; enabled: win.sheet === ""; onActivated: backend.rescan() }
    Shortcut { sequence: "?"; context: Qt.ApplicationShortcut; enabled: win.sheet === ""; onActivated: win.sheet = "help" }
    Shortcut { sequence: "Q"; context: Qt.ApplicationShortcut; enabled: win.sheet === ""; onActivated: Qt.quit() }

    onSheetChanged: {
        if (sheet === "edit")
            Qt.callLater(function() { editTextArea.forceActiveFocus() })
        if (sheet === "link")
            Qt.callLater(function() { linkField.forceActiveFocus() })
    }

    Row {
        anchors.fill: parent

        // Songs
        Rectangle {
            id: rail
            width: win.railNow
            height: parent.height
            visible: !win.compact
            color: theme.rail
            Behavior on color { ColorAnimation { duration: 200 } }

            Column {
                x: 24
                y: 28
                spacing: 2

                Text {
                    text: "歌"
                    font.family: theme.serif
                    font.pixelSize: Math.round(27 * win.railScale)
                    color: theme.ink
                }
                Text {
                    text: "UTA"
                    font.family: theme.mono
                    font.pixelSize: 9
                    font.letterSpacing: 2.4
                    color: theme.faint
                }
            }

            Text {
                x: 25
                y: 80
                width: 220
                text: qsTr("A song, one line at a time")
                font.family: theme.sans
                font.pixelSize: 11
                color: theme.muted
                opacity: 0.85
                wrapMode: Text.Wrap
                lineHeight: 1.25
            }

            ListView {
                id: trackList
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.topMargin: 120
                anchors.bottom: railFooter.top
                clip: true

                model: backend.tracks
                spacing: 2

                delegate: Item {
                    width: ListView.view.width
                    height: Math.round(58 * win.railScale)

                    Rectangle {
                        anchors.fill: parent
                        color: backend.index === index ? theme.canvas
                             : hover.hovered ? Qt.rgba(0, 0, 0, 0.028) : "transparent"
                    }
                    Rectangle {
                        width: 2
                        height: parent.height
                        color: theme.accent
                        opacity: backend.index === index ? 1 : 0
                        Behavior on opacity { NumberAnimation { duration: 200 } }
                    }

                    Column {
                        x: 24
                        width: parent.width - 44
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 3

                        Text {
                            width: parent.width
                            text: modelData.title
                            elide: Text.ElideRight
                            font.family: theme.sans
                            font.pixelSize: Math.round(14 * win.railScale)
                            color: theme.ink
                            opacity: backend.index === index ? 1 : 0.7
                        }
                        Text {
                            width: parent.width
                            text: modelData.artist.length > 0 ? modelData.artist
                                  : modelData.hasAudio ? "" : qsTr("reading only")
                            elide: Text.ElideRight
                            font.family: theme.sans
                            font.pixelSize: Math.round(11 * win.railScale)
                            color: theme.muted
                            opacity: backend.index === index ? 0.9 : 0.6
                        }
                    }

                    HoverHandler { id: hover }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: backend.loadSong(index)
                    }
                }
            }

            Item {
                id: railFooter
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 92

                Rectangle {
                    x: 24
                    width: parent.width - 48
                    height: 1
                    color: theme.hairline
                }
                Text {
                    x: 24
                    y: 16
                    width: parent.width - 48
                    text: backend.folder
                    elide: Text.ElideMiddle
                    font.family: theme.mono
                    font.pixelSize: 10
                    color: theme.faint
                }
                Text {
                    x: 24
                    y: 38
                    width: parent.width - 48
                    text: qsTr("Paste a link, or drop a song here")
                    font.family: theme.sans
                    font.pixelSize: 11
                    color: theme.muted
                    opacity: 0.8
                }
            }
        }

        Rectangle {
            width: win.compact ? 0 : 1
            height: parent.height
            color: theme.hairline
        }

        // Lyrics
        Item {
            id: stage
            width: parent.width - rail.width - 1
            height: parent.height

            // A page, not a wall: the lyrics keep a readable measure and sit
            // in the middle of a wide, tiled window.

            Item {
                id: header
                width: parent.width
                height: headerColumn.height + Math.round(56 * win.ui)

                Column {
                    id: headerColumn
                    x: win.axis
                    y: Math.round(30 * win.ui)
                    width: win.columnWidth
                    spacing: Math.round(7 * win.ui)

                    Text {
                        width: parent.width
                        text: backend.title
                        elide: Text.ElideRight
                        font.family: theme.serif
                        font.pixelSize: Math.round(33 * win.ui)
                        color: theme.ink
                    }
                    Text {
                        width: parent.width
                        visible: backend.artist.length > 0
                        text: backend.artist
                        elide: Text.ElideRight
                        font.family: theme.sans
                        font.pixelSize: 12
                        font.letterSpacing: 0.8
                        color: theme.muted
                        opacity: 0.9
                    }
                    Row {
                        visible: win.compact
                        spacing: Math.round(20 * win.ui)
                        height: Math.round(20 * win.ui)

                        Text {
                            text: "‹ " + qsTr("Previous song")
                            font.family: theme.sans
                            font.pixelSize: Math.max(11, Math.round(12 * win.ui))
                            color: theme.muted
                            opacity: prevHover.hovered ? 1 : 0.8
                            HoverHandler { id: prevHover }
                            MouseArea {
                                anchors.fill: parent
                                anchors.margins: -6
                                cursorShape: Qt.PointingHandCursor
                                onClicked: backend.loadSong(backend.index - 1)
                            }
                        }
                        Text {
                            text: qsTr("%1 of %2 songs").arg(backend.index + 1).arg(backend.tracks.length)
                            font.family: theme.mono
                            font.pixelSize: 11
                            color: theme.faint
                        }
                        Text {
                            text: qsTr("Next song") + " ›"
                            font.family: theme.sans
                            font.pixelSize: Math.max(11, Math.round(12 * win.ui))
                            color: theme.muted
                            opacity: nextHover.hovered ? 1 : 0.8
                            HoverHandler { id: nextHover }
                            MouseArea {
                                anchors.fill: parent
                                anchors.margins: -6
                                cursorShape: Qt.PointingHandCursor
                                onClicked: backend.loadSong(backend.index + 1)
                            }
                        }
                    }

                    Text {
                        width: parent.width
                        visible: !backend.hasAudio
                        text: backend.notice.length > 0 ? backend.notice
                              : qsTr("No audio for this song — Space reads the next line.")
                        font.family: theme.sans
                        font.pixelSize: 11
                        color: backend.notice.length > 0 ? theme.accent : theme.muted
                        opacity: backend.notice.length > 0 ? 0.95 : 0.7
                        wrapMode: Text.Wrap
                        lineHeight: 1.2
                    }
                    Text {
                        width: parent.width
                        visible: backend.hasAudio && backend.notice.length > 0
                        text: backend.notice
                        font.family: theme.sans
                        font.pixelSize: 11
                        color: theme.accent
                        wrapMode: Text.Wrap
                        lineHeight: 1.2
                    }
                }

                Text {
                    anchors.right: headerColumn.right
                    y: Math.round(40 * win.ui)
                    text: backend.hasAudio
                          ? win.clock(backend.position) + " / " + win.clock(backend.duration)
                          : qsTr("%1 of %2").arg(backend.currentLine + 1).arg(backend.lines.length)
                    font.family: theme.mono
                    font.pixelSize: 11
                    color: theme.faint
                }
            }

            // KTV view: the line being sung, large, and the one after it,
            // waiting. Two lines only — a page never holds more than you can
            // sing at once.
            Item {
                id: verse
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: header.bottom
                anchors.bottom: footer.top
                clip: true


                Text {
                    visible: backend.lines.length === 0
                    anchors.centerIn: parent
                    width: Math.min(win.wide, parent.width - 80)
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: qsTr("No lyrics for this song yet. Put a .lrc with [mm:ss] lines beside it, then press R.")
                    font.family: theme.sans
                    font.pixelSize: Math.max(13, Math.round(15 * win.ui))
                    lineHeight: 1.4
                    color: theme.muted
                    opacity: 0.8
                }

                Column {
                    id: ktv
                    width: win.measure
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.verticalCenterOffset: -Math.round(win.lyricSize * 0.4) + shift
                    spacing: Math.round(win.lyricSize * 0.62)

                    property real shift: 0
                    onHeightChanged: console.log("ktv h", height, "y", y)

                    LyricLineItem {
                        width: ktv.width
                        number: backend.currentLine
                        textSize: win.lyricSize
                        highlighted: true
                        marker: true
                        showGloss: true
                        line: backend.lines[backend.currentLine] || ({})
                    }

                    LyricLineItem {
                        width: ktv.width
                        number: backend.currentLine + 1
                        textSize: Math.round(win.lyricSize * 0.65)
                        visible: backend.currentLine + 1 < backend.lines.length
                        line: backend.lines[backend.currentLine + 1] || ({})
                    }
                }

                // Each line change lifts the pair a little, the way a karaoke
                // screen moves on.
                ParallelAnimation {
                    id: reveal
                    NumberAnimation {
                        target: ktv
                        property: "opacity"
                        from: 0.5
                        to: 1
                        duration: 240
                        easing.type: Easing.OutCubic
                    }
                    NumberAnimation {
                        target: ktv
                        property: "shift"
                        from: 16
                        to: 0
                        duration: 320
                        easing.type: Easing.OutCubic
                    }
                }
            }

            Item {
                id: footer
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: Math.round(96 * Math.max(0.92, win.ui))

                Rectangle {
                    width: parent.width
                    height: 1
                    color: theme.hairline
                }
                Rectangle {
                    width: backend.duration > 0
                           ? parent.width * Math.min(1, backend.position / backend.duration) : 0
                    height: 1
                    color: theme.accent
                }

                // The line above the controls seeks through the song.
                MouseArea {
                    y: 0
                    width: parent.width
                    height: 14
                    enabled: backend.hasAudio && backend.duration > 0
                    cursorShape: Qt.PointingHandCursor
                    onClicked: (mouse) => backend.seekRatio(mouse.x / width)
                }

            Row {
                    x: win.axis
                    y: Math.round(24 * Math.max(0.9, win.ui))
                    spacing: 32

                    Text {
                        text: !backend.hasAudio ? qsTr("Next line")
                              : backend.playing ? qsTr("Pause") : qsTr("Play")
                        font.family: theme.sans
                        font.pixelSize: 13
                        font.letterSpacing: 0.4
                        color: theme.ink
                        opacity: playHover.hovered ? 1 : 0.86

                        Rectangle {
                            y: parent.height + 4
                            width: parent.width
                            height: 1
                            color: theme.accent
                            opacity: playHover.hovered ? 1 : 0
                        }
                        HoverHandler { id: playHover }
                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -8
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.playPause()
                        }
                    }

                    Text {
                        text: backend.reading ? qsTr("Reading…") : qsTr("Read this line")
                        font.family: theme.sans
                        font.pixelSize: 13
                        color: backend.reading ? theme.accent : theme.ink
                        opacity: readHover.hovered || backend.reading ? 1 : 0.86
                        enabled: !backend.reading

                        Rectangle {
                            y: parent.height + 4
                            width: parent.width
                            height: 1
                            color: theme.accent
                            opacity: readHover.hovered && !backend.reading ? 1 : 0
                        }
                        HoverHandler { id: readHover }
                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -8
                            enabled: !backend.reading
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.speakCurrent()
                        }
                    }

                    Text {
                        visible: backend.hasAudio
                        text: qsTr("Repeat line")
                        font.family: theme.sans
                        font.pixelSize: 13
                        color: backend.looping ? theme.accent : theme.muted
                        opacity: loopHover.hovered || backend.looping ? 1 : 0.75

                        HoverHandler { id: loopHover }
                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -8
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.toggleLoop()
                        }
                    }

                    Text {
                        visible: backend.listening
                        text: qsTr("Stop listening")
                        font.family: theme.sans
                        font.pixelSize: 13
                        color: theme.accent
                        opacity: 1

                        HoverHandler { id: listenHover }
                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -8
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.readAlong()
                        }
                    }

                    Text {
                        visible: backend.hasAudio
                        text: backend.aligning
                              ? qsTr("Aligning… %1%").arg(backend.alignProgress)
                              : qsTr("Align lyrics")
                        font.family: theme.sans
                        font.pixelSize: 13
                        color: backend.aligning ? theme.accent : theme.ink
                        opacity: backend.aligning ? 1 : (alignHover.hovered ? 1 : 0.86)

                        Rectangle {
                            y: parent.height + 4
                            width: parent.width
                            height: 1
                            color: theme.accent
                            opacity: alignHover.hovered && !backend.aligning ? 1 : 0
                        }
                        HoverHandler { id: alignHover }
                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -8
                            enabled: !backend.aligning
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.alignSong()
                        }
                    }
                }

                Text {
                    x: win.axis
                    y: Math.round(62 * Math.max(0.9, win.ui))
                    width: win.columnWidth
                    elide: Text.ElideRight
                    text: qsTr("Space · ← → line · P read · T align · S listen · L repeat · E reading · Ctrl L link · ? keys")
                    font.family: theme.mono
                    font.pixelSize: 10
                    color: theme.faint
                }
            }
        }
    }

    // Keys
    Item {
        id: helpLayer
        anchors.fill: parent
        z: 10
        visible: win.sheet === "help"
        focus: visible

        Keys.onEscapePressed: win.closeSheet()

        Rectangle {
            anchors.fill: parent
            color: theme.scrim
            opacity: theme.scrimOpacity
            MouseArea { anchors.fill: parent; onClicked: win.closeSheet() }
        }

        Rectangle {
            anchors.centerIn: parent
            width: 620
            height: helpColumn.height + 64
            color: theme.surface
            border.width: 1
            border.color: theme.hairline
            radius: theme.radius

            MouseArea { anchors.fill: parent }

            Column {
                id: helpColumn
                x: 34
                y: 30
                width: parent.width - 68
                spacing: 14

                Text {
                    text: qsTr("Keys")
                    font.family: theme.serif
                    font.pixelSize: 20
                    color: theme.ink
                }

                Repeater {
                    model: win.helpRows
                    delegate: Item {
                        width: helpColumn.width
                        height: Math.max(rowText.implicitHeight, 18)

                        Text {
                            width: 108
                            text: modelData.key
                            font.family: theme.mono
                            font.pixelSize: 11
                            color: theme.accent
                        }
                        Text {
                            id: rowText
                            x: 120
                            width: parent.width - 120
                            text: modelData.text
                            font.family: theme.sans
                            font.pixelSize: 13
                            color: theme.ink
                            opacity: 0.75
                            wrapMode: Text.Wrap
                            lineHeight: 1.2
                        }
                    }
                }

                Text {
                    text: qsTr("? or Esc closes this")
                    font.family: theme.mono
                    font.pixelSize: 10
                    color: theme.faint
                }
            }
        }
    }

    // Reading and meaning for one line
    Item {
        id: editLayer
        anchors.fill: parent
        z: 11
        visible: win.sheet === "edit"
        focus: visible

        Keys.onEscapePressed: win.closeSheet()

        Rectangle {
            anchors.fill: parent
            color: theme.scrim
            opacity: theme.scrimOpacity
            MouseArea { anchors.fill: parent; onClicked: win.closeSheet() }
        }

        Rectangle {
            anchors.centerIn: parent
            width: 660
            height: editColumn.height + 56
            color: theme.surface
            border.width: 1
            border.color: theme.hairline
            radius: theme.radius

            MouseArea { anchors.fill: parent }

            Column {
                id: editColumn
                x: 34
                y: 28
                width: parent.width - 68
                spacing: 14

                Text {
                    text: qsTr("Reading for line %1").arg(win.editing + 1)
                    font.family: theme.serif
                    font.pixelSize: 19
                    color: theme.ink
                }

                Text {
                    width: parent.width
                    text: qsTr("Put the reading right after the word: {漢字|かんじ}. The .lrc file itself is never changed.")
                    font.family: theme.sans
                    font.pixelSize: 11
                    color: theme.muted
                    wrapMode: Text.Wrap
                    lineHeight: 1.25
                }

                TextArea {
                    id: editTextArea
                    width: parent.width
                    height: 186
                    color: theme.ink
                    placeholderText: qsTr("{僕|ぼく}は {歌|うた}を 聴く")
                    placeholderTextColor: theme.faint
                    font.family: theme.serif
                    font.pixelSize: 20
                    wrapMode: TextArea.Wrap
                    padding: 14
                    selectByMouse: true
                    background: Rectangle {
                        color: theme.canvas
                        border.width: 1
                        border.color: theme.hairline
                        radius: theme.radius
                    }
                }

                TextArea {
                    id: glossArea
                    width: parent.width
                    height: 76
                    color: theme.ink
                    placeholderText: qsTr("What it means, in your own words")
                    placeholderTextColor: theme.faint
                    font.family: theme.sans
                    font.pixelSize: 13
                    wrapMode: TextArea.Wrap
                    padding: 12
                    selectByMouse: true
                    background: Rectangle {
                        color: theme.canvas
                        border.width: 1
                        border.color: theme.hairline
                        radius: theme.radius
                    }
                }

                Row {
                    width: parent.width
                    spacing: 28

                    Text {
                        visible: backend.annotatorReady()
                        text: qsTr("Automatic readings")
                        font.family: theme.sans
                        font.pixelSize: 13
                        color: theme.accent
                        opacity: autoHover.hovered ? 1 : 0.9
                        HoverHandler { id: autoHover }
                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -8
                            cursorShape: Qt.PointingHandCursor
                            onClicked: editTextArea.text = backend.annotateText(editTextArea.text)
                        }
                    }

                    Text {
                        text: qsTr("Save")
                        font.family: theme.sans
                        font.pixelSize: 13
                        color: theme.accent
                        opacity: saveHover.hovered ? 1 : 0.9
                        HoverHandler { id: saveHover }
                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -8
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                backend.commitLine(win.editing, editTextArea.text, glossArea.text)
                                win.closeSheet()
                            }
                        }
                    }
                    Text {
                        text: qsTr("Cancel")
                        font.family: theme.sans
                        font.pixelSize: 13
                        color: theme.muted
                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -8
                            cursorShape: Qt.PointingHandCursor
                            onClicked: win.closeSheet()
                        }
                    }
                }
            }
        }
    }

    // One link: an audio file, or the .lrc that goes with it.
    Item {
        id: linkLayer
        anchors.fill: parent
        z: 12
        visible: win.sheet === "link"
        focus: visible

        Keys.onEscapePressed: win.closeSheet()

        Rectangle {
            anchors.fill: parent
            color: theme.scrim
            opacity: theme.scrimOpacity
            MouseArea { anchors.fill: parent; onClicked: win.closeSheet() }
        }

        Rectangle {
            anchors.centerIn: parent
            width: 620
            height: linkColumn.height + 52
            color: theme.surface
            border.width: 1
            border.color: theme.hairline
            radius: theme.radius

            MouseArea { anchors.fill: parent }

            Column {
                id: linkColumn
                x: 32
                y: 26
                width: parent.width - 64
                spacing: 14

                Text {
                    text: qsTr("Open a link")
                    font.family: theme.serif
                    font.pixelSize: 19
                    color: theme.ink
                }

                Text {
                    width: parent.width
                    text: qsTr("A direct audio file, or its .lrc. A .lrc beside the audio is picked up on its own.")
                    font.family: theme.sans
                    font.pixelSize: 11
                    color: theme.muted
                    wrapMode: Text.Wrap
                    lineHeight: 1.25
                }

                TextField {
                    id: linkField
                    width: parent.width
                    height: 46
                    color: theme.ink
                    placeholderText: qsTr("https://example.com/song.mp3")
                    placeholderTextColor: theme.faint
                    font.family: theme.mono
                    font.pixelSize: 12
                    leftPadding: 13
                    rightPadding: 13
                    selectByMouse: true
                    background: Rectangle {
                        color: theme.canvas
                        border.width: 1
                        border.color: linkField.activeFocus ? theme.accent : theme.hairline
                        radius: theme.radius
                        opacity: linkField.activeFocus ? 0.85 : 1
                    }
                    onAccepted: win.submitLink()
                }

                Text {
                    width: parent.width
                    visible: backend.notice.length > 0
                    text: backend.notice
                    font.family: theme.sans
                    font.pixelSize: 11
                    color: theme.accent
                    wrapMode: Text.Wrap
                    lineHeight: 1.25
                }

                Row {
                    width: parent.width
                    spacing: 28

                    Text {
                        text: qsTr("Open")
                        font.family: theme.sans
                        font.pixelSize: 13
                        color: theme.accent
                        opacity: openHover.hovered ? 1 : 0.9
                        HoverHandler { id: openHover }
                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -8
                            cursorShape: Qt.PointingHandCursor
                            onClicked: win.submitLink()
                        }
                    }
                    Text {
                        text: qsTr("Cancel")
                        font.family: theme.sans
                        font.pixelSize: 13
                        color: theme.muted
                        MouseArea {
                            anchors.fill: parent
                            anchors.margins: -8
                            cursorShape: Qt.PointingHandCursor
                            onClicked: win.closeSheet()
                        }
                    }
                }
            }
        }
    }

    DropArea {
        anchors.fill: parent
        z: 20
        onDropped: (drop) => {
            if (!drop.hasUrls || drop.urls.length === 0)
                return
            var path = decodeURIComponent(drop.urls[0].toString().replace(/^file:\/\//, ""))
            backend.openPath(path)
            drop.accept()
        }
    }

    Connections {
        target: backend
        function onCurrentLineChanged() { reveal.restart() }
        function onLinesChanged() { reveal.restart() }
    }
}
