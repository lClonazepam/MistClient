import QtQuick
import QtQuick.Controls

Item {
    id: root

    property string title
    property string description
    property bool checked: false
    property bool dark: false
    property bool reducedMotion: false
    signal toggled(bool checked)

    implicitHeight: description.length ? 68 : 54

    Column {
        anchors.left: parent.left
        anchors.right: control.left
        anchors.rightMargin: 20
        anchors.verticalCenter: parent.verticalCenter
        spacing: 4
        Text {
            text: root.title
            color: root.dark ? "#ffffff" : "#171c20"
            font.pixelSize: 14
            font.weight: Font.Medium
        }
        Text {
            width: parent.width
            visible: root.description.length > 0
            text: root.description
            color: root.dark ? "#c5ced4" : "#71808a"
            font.pixelSize: 12
            wrapMode: Text.WordWrap
        }
    }

    Switch {
        id: control
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        checked: root.checked
        onToggled: root.toggled(checked)
        indicator: Rectangle {
            implicitWidth: 42
            implicitHeight: 24
            radius: 12
            color: control.checked ? "#2aabee" : (root.dark ? "#48565f" : "#c5ced4")
            Behavior on color {
                enabled: !root.reducedMotion
                ColorAnimation { duration: 140 }
            }
            Rectangle {
                width: 18
                height: 18
                radius: 9
                y: 3
                x: control.checked ? 21 : 3
                color: control.checked ? "#ffffff" : (root.dark ? "#dde4e8" : "#ffffff")
                Behavior on x {
                    enabled: !root.reducedMotion
                    NumberAnimation { duration: 180; easing.type: Easing.OutBack }
                }
            }
        }
    }
}
