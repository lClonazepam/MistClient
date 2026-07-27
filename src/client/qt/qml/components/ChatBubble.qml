import QtQuick

Item {
    id: root

    property string messageText
    property string timeText
    property bool outgoing: false
    property bool burn: false
    property int burnSeconds: 0
    property bool read: false
    property bool revealed: false
    property bool dark: false
    property bool reducedMotion: false
    property int modelRow: -1
    property int remaining: burnSeconds
    property real entranceProgress: reducedMotion ? 1 : 0
    property real fragmentProgress: 0
    readonly property bool countdownActive: burn && remaining > 0 &&
        ((outgoing && read) || (!outgoing && revealed))
    signal expired(int row)
    signal revealRequested(int row)

    implicitHeight: bubble.height + 10

    Rectangle {
        id: bubble
        width: Math.min(520, Math.max(150, message.implicitWidth + 38))
        height: message.implicitHeight + 42
        anchors.right: root.outgoing ? parent.right : undefined
        anchors.left: root.outgoing ? undefined : parent.left
        radius: 8
        color: root.outgoing ? "#2aabee" : (root.dark ? "#242b30" : "#ffffff")
        border.width: root.burn ? 1 : 0
        border.color: root.burn ? "#f0645a" : "transparent"
        opacity: root.entranceProgress * (1 - root.fragmentProgress)
        scale: 0.96 + root.entranceProgress * 0.04 - root.fragmentProgress * 0.025
        clip: true

        Text {
            id: message
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 14
            text: root.messageText
            color: root.outgoing ? "#ffffff" : (root.dark ? "#ffffff" : "#171c20")
            font.pixelSize: 14
            lineHeight: 1.35
            wrapMode: Text.Wrap
        }

        Row {
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.rightMargin: 12
            anchors.bottomMargin: 8
            spacing: 6
            Text {
                visible: root.burn && (root.outgoing ? root.read : root.revealed)
                text: root.remaining + "s"
                color: root.outgoing ? "#ddf5ff" : "#f0645a"
                font.pixelSize: 11
            }
            Text {
                text: root.timeText + (root.outgoing ? (root.read ? "  ✓✓" : "  ✓") : "")
                color: root.outgoing ? "#ddf5ff" : "#71808a"
                font.pixelSize: 11
            }
        }

        Canvas {
            id: privacyMask
            anchors.fill: parent
            visible: root.burn && !root.outgoing && !root.revealed
            property int phase: 0
            onPaint: {
                var ctx = getContext("2d")
                ctx.fillStyle = root.dark ? "#20272c" : "#e7edf0"
                ctx.fillRect(0, 0, width, height)
                for (var y = -8; y < height + 8; y += 7) {
                    for (var x = -8; x < width + 8; x += 7) {
                        var seed = (x * 17 + y * 31 + phase * 13) % 19
                        ctx.globalAlpha = 0.18 + (seed % 7) * 0.055
                        ctx.fillStyle = seed % 4 === 0 ? "#2aabee" : (root.dark ? "#8b99a2" : "#62737d")
                        ctx.fillRect(x + ((y + phase) % 5), y + ((x - phase) % 4), 2, 2)
                    }
                }
                ctx.globalAlpha = 1
            }
            Timer {
                interval: 80
                repeat: true
                running: privacyMask.visible && !root.reducedMotion
                onTriggered: {
                    privacyMask.phase = (privacyMask.phase + 1) % 40
                    privacyMask.requestPaint()
                }
            }
            Component.onCompleted: requestPaint()
        }

        TapHandler {
            enabled: root.burn && !root.outgoing && !root.revealed
            onTapped: root.revealRequested(root.modelRow)
        }
    }

    Repeater {
        model: root.burn ? 48 : 0
        Rectangle {
            required property int index
            readonly property int columns: 8
            readonly property real tileWidth: bubble.width / columns
            readonly property real tileHeight: bubble.height / 6
            readonly property real originX: bubble.x + (index % columns) * tileWidth
            readonly property real originY: bubble.y + Math.floor(index / columns) * tileHeight
            width: tileWidth + 0.5
            height: tileHeight + 0.5
            x: originX + (((index * 37) % 17) - 8) * root.fragmentProgress * 3.2
            y: originY + (((index * 23) % 19) - 9) * root.fragmentProgress * 2.4
            rotation: (((index * 29) % 21) - 10) * root.fragmentProgress
            color: root.outgoing ? "#2aabee" : (root.dark ? "#242b30" : "#ffffff")
            opacity: root.fragmentProgress > 0 ? (1 - root.fragmentProgress) * 0.92 : 0
            visible: opacity > 0
        }
    }

    Timer {
        interval: 1000
        repeat: true
        running: root.countdownActive && root.fragmentProgress === 0
        onTriggered: {
            root.remaining -= 1
            if (root.remaining <= 0)
                fragment.start()
        }
    }

    NumberAnimation {
        id: entrance
        target: root
        property: "entranceProgress"
        to: 1
        duration: root.reducedMotion ? 0 : 220
        easing.type: Easing.OutBack
    }
    NumberAnimation {
        id: fragment
        target: root
        property: "fragmentProgress"
        to: 1
        duration: root.reducedMotion ? 20 : 520
        easing.type: Easing.InCubic
        onFinished: root.expired(root.modelRow)
    }

    Component.onCompleted: entrance.start()
}
