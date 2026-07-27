import QtQuick
import QtQuick.Controls

Button {
    id: root

    property bool selected: false
    property bool dark: false
    property bool reducedMotion: false
    property url iconSource
    property string label

    implicitWidth: 228
    implicitHeight: 44
    hoverEnabled: true
    leftPadding: 14
    rightPadding: 14

    background: Rectangle {
        radius: 6
        color: root.selected
            ? (root.dark ? "#153f54" : "#ddf5ff")
            : (root.hovered ? (root.dark ? "#242b30" : "#eef2f4") : "transparent")
        Behavior on color {
            enabled: !root.reducedMotion
            ColorAnimation { duration: 140 }
        }
    }

    contentItem: Row {
        spacing: 12
        Image {
            anchors.verticalCenter: parent.verticalCenter
            width: 19
            height: 19
            source: root.iconSource
            opacity: root.selected ? 1 : 0.7
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: root.label
            color: root.selected
                ? (root.dark ? "#7bd7ff" : "#126e9e")
                : (root.dark ? "#dde4e8" : "#242b30")
            font.pixelSize: 14
            font.weight: Font.Medium
        }
    }

    scale: down ? 0.975 : 1
    Behavior on scale {
        enabled: !root.reducedMotion
        NumberAnimation { duration: 80; easing.type: Easing.OutCubic }
    }
}
