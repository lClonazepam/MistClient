import QtQuick

Item {
    id: root

    property string messageText
    property string timeText
    property bool outgoing: false
    property bool burn: false
    property int burnSeconds: 0
    property bool read: false
    property bool dark: false
    property bool reducedMotion: false
    property int modelRow: -1
    property int remaining: burnSeconds
    property bool dissolving: false
    signal expired(int row)

    implicitHeight: bubble.height + 10

    Rectangle {
        id: bubble
        width: Math.min(520, Math.max(150, message.implicitWidth + 38))
        height: message.implicitHeight + 42
        anchors.right: root.outgoing ? parent.right : undefined
        anchors.left: root.outgoing ? undefined : parent.left
        radius: 8
        color: root.outgoing
            ? "#2aabee"
            : (root.dark ? "#242b30" : "#ffffff")
        border.width: root.burn ? 1 : 0
        border.color: root.burn ? "#f0645a" : "transparent"
        opacity: root.dissolving ? 0 : 1
        scale: root.dissolving ? 0.96 : 1

        Behavior on opacity {
            enabled: !root.reducedMotion
            NumberAnimation { duration: 420; easing.type: Easing.InCubic }
        }
        Behavior on scale {
            enabled: !root.reducedMotion
            NumberAnimation { duration: 420; easing.type: Easing.InCubic }
        }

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
                visible: root.burn
                text: root.remaining + "s"
                color: root.outgoing ? "#ddf5ff" : "#f0645a"
                font.pixelSize: 11
            }
            Text {
                text: root.timeText + (root.outgoing ? (root.read ? "  ✓✓" : "  ✓") : "")
                color: root.outgoing ? "#ddf5ff" : (root.dark ? "#71808a" : "#71808a")
                font.pixelSize: 11
            }
        }

        Repeater {
            model: root.burn ? 22 : 0
            Rectangle {
                required property int index

                width: index % 5 === 0 ? 3 : 2
                height: width
                radius: width / 2
                x: root.dissolving
                    ? bubble.width / 2 + Math.cos(index * 2.399) * (50 + index * 4)
                    : (index * 47 + 19) % Math.max(1, bubble.width)
                y: root.dissolving
                    ? bubble.height / 2 + Math.sin(index * 2.399) * (30 + index * 3)
                    : (index * 31 + 11) % Math.max(1, bubble.height)
                color: index % 4 === 0 ? "#e9a23b" : "#f0645a"
                opacity: root.dissolving ? 0 : 0.34
                Behavior on x {
                    enabled: !root.reducedMotion
                    NumberAnimation { duration: 420; easing.type: Easing.OutCubic }
                }
                Behavior on y {
                    enabled: !root.reducedMotion
                    NumberAnimation { duration: 420; easing.type: Easing.OutCubic }
                }
                Behavior on opacity {
                    enabled: !root.reducedMotion
                    NumberAnimation { duration: 420 }
                }
            }
        }
    }

    Timer {
        interval: 1000
        repeat: true
        running: root.burn && !root.dissolving && root.remaining > 0
        onTriggered: {
            root.remaining -= 1
            if (root.remaining <= 0) {
                root.dissolving = true
                removeTimer.start()
            }
        }
    }
    Timer {
        id: removeTimer
        interval: root.reducedMotion ? 20 : 440
        onTriggered: root.expired(root.modelRow)
    }

    Component.onCompleted: {
        if (!root.reducedMotion) {
            bubble.opacity = 0
            bubble.scale = 0.94
            entrance.start()
        }
    }
    ParallelAnimation {
        id: entrance
        NumberAnimation { target: bubble; property: "opacity"; to: 1; duration: 180 }
        NumberAnimation { target: bubble; property: "scale"; to: 1; duration: 220; easing.type: Easing.OutBack }
    }
}
