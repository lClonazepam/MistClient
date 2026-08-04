pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "components"

// TODO: Split Full/Lite into separate QML roots once Lite grows past this manageable祖传分支.
ApplicationWindow {
    id: app

    width: mistMobile ? 420 : 1440
    height: mistMobile ? 820 : 900
    minimumWidth: mistMobile ? 360 : 1024
    minimumHeight: mistMobile ? 480 : 720
    visible: true
    title: mistLite ? "MIST Lite" : "MIST"
    color: appBg

    property int section: 0
    property bool compact: width < 1180
    property bool burnMode: false
    property color appBg: mist.darkMode ? "#101417" : "#f7f9fa"
    property color sidebarBg: mist.darkMode ? "#171c20" : "#ffffff"
    property color panelBg: mist.darkMode ? "#171c20" : "#ffffff"
    property color subtleBg: mist.darkMode ? "#242b30" : "#eef2f4"
    property color hoverBg: mist.darkMode ? "#242b30" : "#eef2f4"
    property color textPrimary: mist.darkMode ? "#ffffff" : "#171c20"
    property color textSecondary: mist.darkMode ? "#c5ced4" : "#71808a"
    property color borderColor: mist.darkMode ? "#242b30" : "#dde4e8"
    property color accent: "#2aabee"
    property color accentText: mist.darkMode ? "#7bd7ff" : "#126e9e"
    property color success: "#35c58a"
    property color danger: "#f0645a"
    property color warning: "#e9a23b"
    property bool startupBindingPrompted: false
    property bool privacyPromptHandled: false

    onBurnModeChanged: mist.setComposeBurn(burnMode)

    function openPrivacyPromptIfNeeded() {
        if (!privacyPromptHandled && mist.networkPrivacyConfirmationRequired) {
            privacyPromptDialog.open()
            return true
        }
        return false
    }

    function openBindingIfReady(forceOpen) {
        if (mist.networkPrivacyConfirmationRequired || mist.bound)
            return
        if (!forceOpen && startupBindingPrompted)
            return
        startupBindingPrompted = true
        Qt.callLater(function() {
            bindDialog.open()
            totpCode.forceActiveFocus()
        })
    }

    function jumpToProxySettings() {
        privacyPromptDialog.close()
        privacyWarningDialog.close()
        app.section = 3
        Qt.callLater(function() {
            if (settingsFlick && proxyConfigBlock)
                settingsFlick.contentY = Math.max(0, proxyConfigBlock.y - 18)
        })
    }

    function learnProxySetup() {
        mist.openProxyGuide()
        jumpToProxySettings()
    }

    function receiveTtlMs() {
        return receiveKeepSwitch.checked ? receiveSessionMinutes.value * 60000 : 120000
    }

    function receiveMessageLimit() {
        return receiveKeepSwitch.checked ? receiveSessionMessages.value : 1
    }

    function publishReceivePolicy() {
        if (!mistLite)
            mist.setReceivePolicy(receiveKeepSwitch.checked, receiveTtlMs(), receiveMessageLimit())
    }

    function burnDurationSeconds() {
        if (!app.burnMode)
            return 0
        return Math.max(5, Math.min(300, burnSeconds.value))
    }

    Behavior on appBg {
        enabled: !mist.reducedMotion
        ColorAnimation { duration: 300 }
    }
    Behavior on sidebarBg {
        enabled: !mist.reducedMotion
        ColorAnimation { duration: 300 }
    }
    Behavior on panelBg {
        enabled: !mist.reducedMotion
        ColorAnimation { duration: 300 }
    }

    component MistButton: Button {
        id: control
        property bool primary: false
        property bool dangerStyle: false
        implicitHeight: 40
        leftPadding: 16
        rightPadding: 16
        hoverEnabled: true
        font.pixelSize: 14
        font.weight: Font.Medium
        contentItem: Text {
            text: control.text
            color: control.primary ? "#ffffff"
                : (control.dangerStyle ? app.danger : app.textPrimary)
            font: control.font
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        background: Rectangle {
            radius: 7
            color: control.primary
                ? (control.down ? "#126e9e" : (control.hovered ? "#168ac7" : app.accent))
                : (control.hovered ? app.hoverBg : "transparent")
            border.width: control.primary ? 0 : 1
            border.color: control.dangerStyle ? app.danger : app.borderColor
            Behavior on color {
                enabled: !mist.reducedMotion
                ColorAnimation { duration: 140 }
            }
        }
        scale: down ? 0.975 : 1
        Behavior on scale {
            enabled: !mist.reducedMotion
            NumberAnimation { duration: 80; easing.type: Easing.OutCubic }
        }
    }

    component IconButton: Button {
        id: iconControl
        property url source
        property string tip
        property bool selected: false
        implicitWidth: 38
        implicitHeight: 38
        hoverEnabled: true
        display: AbstractButton.IconOnly
        icon.source: source
        icon.width: 18
        icon.height: 18
        icon.color: app.textSecondary
        ToolTip.visible: hovered && tip.length > 0
        ToolTip.text: tip
        background: Rectangle {
            radius: 6
            color: iconControl.selected ? app.subtleBg : (iconControl.hovered ? app.hoverBg : "transparent")
            Behavior on color {
                enabled: !mist.reducedMotion
                ColorAnimation { duration: 140 }
            }
        }
        scale: down ? 0.94 : 1
        Behavior on scale {
            enabled: !mist.reducedMotion
            NumberAnimation { duration: 80 }
        }
    }

    component MobileNavButton: Button {
        id: navControl
        property int navIndex: 0
        property url source
        property string label
        property bool selected: app.section === navIndex
        Layout.fillWidth: true
        Layout.fillHeight: true
        hoverEnabled: false
        leftPadding: 0
        rightPadding: 0
        topPadding: 0
        bottomPadding: 0
        background: Rectangle {
            radius: 7
            color: navControl.selected ? app.subtleBg : "transparent"
            Behavior on color {
                enabled: !mist.reducedMotion
                ColorAnimation { duration: 140 }
            }
        }
        contentItem: Item {
            implicitWidth: 72
            implicitHeight: 58
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                width: navControl.selected ? 22 : 0
                height: 3
                radius: 2
                color: app.accent
                Behavior on width {
                    enabled: !mist.reducedMotion
                    NumberAnimation { duration: 140; easing.type: Easing.OutCubic }
                }
            }
            Column {
                anchors.centerIn: parent
                width: parent.width
                spacing: 3
                Image {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 21
                    height: 21
                    source: navControl.source
                    opacity: navControl.selected ? 1 : 0.62
                    fillMode: Image.PreserveAspectFit
                }
                Text {
                    width: parent.width
                    text: navControl.label
                    color: navControl.selected ? app.accent : app.textSecondary
                    font.pixelSize: 11
                    font.weight: navControl.selected ? Font.DemiBold : Font.Medium
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    maximumLineCount: 1
                }
            }
        }
        onClicked: app.section = navIndex
    }

    component CompactSpinBox: SpinBox {
        id: spin
        editable: true
        stepSize: 5
        implicitWidth: 112
        implicitHeight: 34
        font.pixelSize: 13
        font.weight: Font.DemiBold

        background: Rectangle {
            radius: 7
            color: app.subtleBg
            opacity: spin.enabled ? 0.82 : 0.42
            border.width: 1
            border.color: app.borderColor
        }
        contentItem: TextInput {
            text: spin.displayText
            color: app.textPrimary
            selectionColor: app.accent
            selectedTextColor: "#ffffff"
            font: spin.font
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            readOnly: !spin.editable
            validator: IntValidator { bottom: spin.from; top: spin.to }
            inputMethodHints: Qt.ImhDigitsOnly
            selectByMouse: true
        }
        up.indicator: Rectangle {
            x: spin.mirrored ? 0 : parent.width - width
            y: 0
            width: 28
            height: parent.height
            radius: 7
            color: app.danger
            opacity: spin.enabled ? (spin.up.pressed ? 0.28 : 0.14) : 0.06
            Text {
                anchors.centerIn: parent
                text: "+"
                color: app.danger
                font.pixelSize: 16
                font.weight: Font.DemiBold
            }
        }
        down.indicator: Rectangle {
            x: spin.mirrored ? parent.width - width : 0
            y: 0
            width: 28
            height: parent.height
            radius: 7
            color: app.danger
            opacity: spin.enabled ? (spin.down.pressed ? 0.28 : 0.14) : 0.06
            Text {
                anchors.centerIn: parent
                text: "-"
                color: app.danger
                font.pixelSize: 18
                font.weight: Font.DemiBold
            }
        }
    }

    component MistField: TextField {
        id: field
        implicitHeight: 44
        leftPadding: 14
        rightPadding: 14
        color: app.textPrimary
        placeholderTextColor: app.textSecondary
        selectionColor: app.accent
        selectedTextColor: "#ffffff"
        font.pixelSize: 14
        background: Rectangle {
            radius: 7
            color: app.panelBg
            border.width: field.activeFocus ? 2 : 1
            border.color: field.activeFocus ? app.accent : app.borderColor
            Behavior on border.color {
                enabled: !mist.reducedMotion
                ColorAnimation { duration: 140 }
            }
        }
    }

    ParticleField {
        id: particles
        anchors.fill: parent
        z: 0
        accent: app.accent
        secondary: app.success
        reducedMotion: mist.reducedMotion
    }

    Connections {
        target: mist
        function onConnectionPulse() {
            particles.burst()
            workspaceParticles.burst()
        }
        function onMessagePulse(outgoing) {
			app.section = 1
            if (!outgoing) {
                particles.burst()
                workspaceParticles.burst()
            }
        }
        function onFileTransferPulse() {
            particles.burst()
            workspaceParticles.burst()
        }
        function onConnectedChanged() {
            if (mist.connected)
                app.section = 1
        }
        function onBoundChanged() {
            if (mist.bound) {
                bindDialog.close()
            } else if (!mist.networkPrivacyConfirmationRequired) {
                app.openBindingIfReady(true)
            }
        }
        function onNetworkPrivacyChanged() {
            if (!mist.networkPrivacyConfirmationRequired) {
                privacyPromptDialog.close()
                privacyWarningDialog.close()
                app.openBindingIfReady(false)
            } else {
                app.openPrivacyPromptIfNeeded()
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0
        z: 1

        Rectangle {
            Layout.preferredWidth: mistMobile ? 0 : 276
            Layout.fillHeight: true
            visible: !mistMobile
            color: app.sidebarBg
            border.width: 0

            Behavior on color {
                enabled: !mist.reducedMotion
                ColorAnimation { duration: 300 }
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 24
                spacing: 0

                RowLayout {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 52
                    Text {
                        text: "MIST"
                        color: app.textPrimary
                        font.pixelSize: 20
                        font.weight: Font.DemiBold
                    }
                    Item { Layout.fillWidth: true }
                    Rectangle {
                        Layout.preferredWidth: 8
                        Layout.preferredHeight: 8
                        radius: 4
                        color: mist.online ? app.success : app.warning
                        SequentialAnimation on opacity {
                            running: mist.online && !mist.reducedMotion
                            loops: Animation.Infinite
                            NumberAnimation { to: 0.42; duration: 900; easing.type: Easing.InOutSine }
                            NumberAnimation { to: 1; duration: 900; easing.type: Easing.InOutSine }
                        }
                    }
                }

                Item { Layout.preferredHeight: 22 }

                SidebarButton {
                    selected: app.section === 0
                    dark: mist.darkMode
                    reducedMotion: mist.reducedMotion
                    iconSource: Qt.resolvedUrl("../icons/home.svg")
                    label: mist.chinese ? "中继" : "Relay"
                    onClicked: app.section = 0
                }
                SidebarButton {
                    selected: app.section === 1
                    dark: mist.darkMode
                    reducedMotion: mist.reducedMotion
                    iconSource: Qt.resolvedUrl("../icons/activity.svg")
                    label: mist.chinese ? "当前会话" : "Current session"
                    onClicked: app.section = 1
                }
                SidebarButton {
                    selected: app.section === 2
                    dark: mist.darkMode
                    reducedMotion: mist.reducedMotion
                    iconSource: Qt.resolvedUrl("../icons/shield.svg")
                    label: mist.chinese ? "活动" : "Activity"
                    onClicked: app.section = 2
                }
                SidebarButton {
                    selected: app.section === 3
                    dark: mist.darkMode
                    reducedMotion: mist.reducedMotion
                    iconSource: Qt.resolvedUrl("../icons/settings.svg")
                    label: mist.chinese ? "设置" : "Settings"
                    onClicked: app.section = 3
                }

                Item { Layout.fillHeight: true }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 1
                    color: app.borderColor
                }
                Item { Layout.preferredHeight: 15 }
                Text {
                    Layout.fillWidth: true
                    text: mist.chinese ? "实时身份" : "LIVE IDENTITY"
                    color: app.textSecondary
                    font.pixelSize: 10
                    font.weight: Font.Medium
                }
                Item { Layout.preferredHeight: 8 }
                Text {
                    Layout.fillWidth: true
                    text: mist.liveId.length ? mist.liveId : (mist.chinese ? "等待身份同步" : "Waiting for identity")
                    color: app.textPrimary
                    font.pixelSize: 13
                    font.weight: Font.Medium
                    elide: Text.ElideMiddle
                }
                Text {
                    Layout.fillWidth: true
                    text: mist.statusText
                    color: app.textSecondary
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
                Item { Layout.preferredHeight: 16 }
                RowLayout {
                    Layout.fillWidth: true
                    IconButton {
                        source: mist.darkMode ? Qt.resolvedUrl("../icons/sun.svg") : Qt.resolvedUrl("../icons/moon.svg")
                        tip: mist.chinese ? "切换主题" : "Switch theme"
                        onClicked: mist.darkMode = !mist.darkMode
                    }
                    IconButton {
                        source: Qt.resolvedUrl("../icons/languages.svg")
                        tip: mist.chinese ? "切换语言" : "Switch language"
                        onClicked: mist.chinese = !mist.chinese
                    }
                    Item { Layout.fillWidth: true }
                    IconButton {
                        source: Qt.resolvedUrl("../icons/zap.svg")
                        tip: mist.chinese ? "紧急停止" : "Emergency stop"
                        onClicked: emergencyDialog.open()
                    }
                }
            }

            Rectangle {
                anchors.right: parent.right
                width: 1
                height: parent.height
                color: app.borderColor
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: Qt.rgba(app.appBg.r, app.appBg.g, app.appBg.b, 0.93)

            Behavior on color {
                enabled: !mist.reducedMotion
                ColorAnimation { duration: 300 }
            }

            ParticleField {
                id: workspaceParticles
                anchors.fill: parent
                z: 0
                opacity: mist.darkMode ? 0.7 : 0.4
                accent: app.accent
                secondary: app.success
                reducedMotion: mist.reducedMotion
            }

            ColumnLayout {
                anchors.fill: parent
                spacing: 0
                z: 1

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 64
                    color: "transparent"
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 34
                        anchors.rightMargin: 34
                        Text {
                            text: [
                                mist.chinese ? "中继" : "Relay",
                                mist.chinese ? "当前会话" : "Current session",
                                mist.chinese ? "活动" : "Activity",
                                mist.chinese ? "设置" : "Settings"
                            ][app.section]
                            color: app.textPrimary
                            font.pixelSize: 17
                            font.weight: Font.DemiBold
                        }
                        Item { Layout.fillWidth: true }
                        BusyIndicator {
                            visible: mist.busy
                            running: visible
                            implicitWidth: 24
                            implicitHeight: 24
                        }
                        Text {
                            visible: !mist.busy
                            text: mist.online
                                ? (mist.chinese ? "已加密 · 在线" : "Encrypted · Online")
                                : (mist.chinese ? "正在连接" : "Connecting")
                            color: mist.online ? app.success : app.textSecondary
                            font.pixelSize: 12
                        }
                    }
                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: 1
                        color: app.borderColor
                    }
                }

                StackLayout {
                    id: pageStack
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    currentIndex: app.section

                    onCurrentIndexChanged: {
                        if (!mist.reducedMotion)
                            pageEntrance.restart()
                    }

                    Item {
                        id: relayPage
                        Flickable {
                            anchors.fill: parent
                            contentWidth: width
                            contentHeight: relayContent.height + (mistMobile ? 120 : 72)
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds

                            Column {
                                id: relayContent
                                x: mistMobile ? 28 : 46
                                y: 40
                                width: parent.width - x * 2
                                spacing: 0

                                Text {
                                    text: mist.chinese ? "您的实时身份" : "Your live identity"
                                    color: app.textSecondary
                                    font.pixelSize: 12
                                    font.weight: Font.Medium
                                }
                                Item {
                                    width: parent.width
                                    height: mistMobile ? 150 : 128
                                    Text {
                                        id: liveIdText
                                        y: 12
                                        width: mistMobile ? parent.width : Math.max(160, liveIdActions.x - 12)
                                        text: mist.liveId.length ? mist.liveId : "MIST-••••-••• •••"
                                        color: app.textPrimary
                                        font.pixelSize: mistMobile ? Math.min(27, Math.max(22, relayContent.width / 14)) : Math.min(32, Math.max(22, relayContent.width / 25))
                                        font.weight: Font.DemiBold
                                        font.letterSpacing: 0
                                        elide: Text.ElideMiddle
                                        maximumLineCount: 1
                                    }
                                    Row {
                                        id: liveIdActions
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.topMargin: mistMobile ? 58 : 8
                                        spacing: 8
                                        IconButton {
                                            source: Qt.resolvedUrl("../icons/copy.svg")
                                            tip: mist.chinese ? "复制 Live ID" : "Copy Live ID"
                                            enabled: mist.liveId.length > 0
                                            onClicked: mist.copyText(mist.liveId)
                                        }
                                        IconButton {
                                            source: Qt.resolvedUrl("../icons/activity.svg")
                                            tip: mist.chinese ? "立即轮换" : "Rotate now"
                                            enabled: mist.online
                                            onClicked: mist.rotateIdentity()
                                        }
                                    }
                                    Rectangle {
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        height: 3
                                        radius: 2
                                        color: app.borderColor
                                        Rectangle {
                                            height: parent.height
                                            radius: 2
                                            width: parent.width * Math.max(0, Math.min(1, mist.identityProgress))
                                            color: app.accent
                                            Behavior on width {
                                                enabled: !mist.reducedMotion
                                                NumberAnimation { duration: 900; easing.type: Easing.Linear }
                                            }
                                        }
                                    }
                                    Text {
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        anchors.bottomMargin: mistMobile ? 16 : 12
                                        text: mist.chinese
                                            ? mist.identitySeconds + " 秒后轮换"
                                            : "Rotates in " + mist.identitySeconds + "s"
                                        color: app.textSecondary
                                        font.pixelSize: 11
                                    }
                                }

                                Rectangle { width: parent.width; height: 1; color: app.borderColor }
                                Item { width: 1; height: 32 }

                                Text {
									visible: !mistLite
                                    text: mist.chinese ? "连接到另一台设备" : "Connect to another device"
                                    color: app.textPrimary
                                    font.pixelSize: 20
                                    font.weight: Font.DemiBold
                                }
                                Text {
									visible: !mistLite
                                    width: parent.width
                                    topPadding: 8
                                    text: mist.chinese
                                        ? "使用对方当前 Live ID，或使用线下收到的一次性密钥。"
                                        : "Use the other device's current Live ID, or a one-time key received out of band."
                                    color: app.textSecondary
                                    font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }
                                Item { visible: !mistLite; width: 1; height: 22 }

                                Row {
									visible: !mistLite
                                    spacing: 8
                                    Rectangle {
                                        width: mistMobile ? (relayContent.width - 8) / 2 : 126
                                        height: 34
                                        radius: 6
                                        color: strictMode.checked ? app.subtleBg : "transparent"
                                        Text {
                                            anchors.centerIn: parent
                                            text: mist.chinese ? "Live ID" : "Live ID"
                                            color: app.textPrimary
                                            font.pixelSize: 12
                                            font.weight: Font.Medium
                                        }
                                        MouseArea { id: strictMode; anchors.fill: parent; property bool checked: !keyMode.checked; onClicked: keyMode.checked = false }
                                    }
                                    Rectangle {
                                        width: mistMobile ? (relayContent.width - 8) / 2 : 146
                                        height: 34
                                        radius: 6
                                        color: keyMode.checked ? app.subtleBg : "transparent"
                                        Text {
                                            anchors.centerIn: parent
                                            text: mist.chinese ? "一次性密钥" : "One-time key"
                                            color: app.textPrimary
                                            font.pixelSize: 12
                                            font.weight: Font.Medium
                                        }
                                        MouseArea { id: keyMode; anchors.fill: parent; property bool checked: false; onClicked: checked = true }
                                    }
                                }
                                Item { visible: !mistLite; width: 1; height: 12 }
                                RowLayout {
									visible: !mistLite && !mistMobile
                                    width: parent.width
                                    spacing: 10
                                    MistField {
                                        id: targetField
                                        Layout.fillWidth: true
                                        placeholderText: keyMode.checked
                                            ? (mist.chinese ? "粘贴一次性密钥" : "Paste one-time key")
                                            : (mist.chinese ? "输入 MIST Live ID" : "Enter MIST Live ID")
                                        onAccepted: connectButton.clicked()
                                    }
                                    MistButton {
                                        id: connectButton
                                        primary: true
                                        text: mist.chinese ? "连接" : "Connect"
                                        enabled: targetField.text.trim().length > 0 && !mist.busy
                                        onClicked: {
                                            if (keyMode.checked)
												mist.redeemKey(targetField.text, false, 120000, 1)
                                            else
												mist.connectTarget(targetField.text, false, 120000, 1)
                                        }
                                    }
                                }
                                ColumnLayout {
									visible: !mistLite && mistMobile
                                    width: parent.width
                                    spacing: 10
                                    MistField {
                                        id: targetFieldMobile
                                        Layout.fillWidth: true
                                        placeholderText: keyMode.checked
                                            ? (mist.chinese ? "粘贴一次性密钥" : "Paste one-time key")
                                            : (mist.chinese ? "输入 MIST Live ID" : "Enter MIST Live ID")
                                        onAccepted: connectButtonMobile.clicked()
                                    }
                                    MistButton {
                                        id: connectButtonMobile
                                        Layout.fillWidth: true
                                        primary: true
                                        text: mist.chinese ? "连接" : "Connect"
                                        enabled: targetFieldMobile.text.trim().length > 0 && !mist.busy
                                        onClicked: {
                                            if (keyMode.checked)
												mist.redeemKey(targetFieldMobile.text, false, 120000, 1)
                                            else
												mist.connectTarget(targetFieldMobile.text, false, 120000, 1)
                                        }
                                    }
                                }
                                Item { visible: !mistLite; width: 1; height: 12 }
                                ToggleRow {
                                    id: keepSwitch
									visible: false
                                    width: parent.width
                                    title: mist.chinese ? "保持会话" : "Keep chat"
                                    description: mist.chinese
                                        ? "默认关闭：发送一条消息后自动断开。"
                                        : "Off by default: disconnect after one message."
                                    dark: mist.darkMode
                                    reducedMotion: mist.reducedMotion
                                    onToggled: function(value) { checked = value }
                                }
								RowLayout {
									visible: false
									width: parent.width
									spacing: 10
									Text { text: mist.chinese ? "持续时长" : "Duration"; color: app.textSecondary; font.pixelSize: 12 }
									SpinBox { id: sessionMinutes; from: 1; to: 60; value: 10; editable: true }
									Text { text: mist.chinese ? "分钟" : "min"; color: app.textSecondary; font.pixelSize: 12 }
									Item { Layout.preferredWidth: 12 }
									Text { text: mist.chinese ? "消息次数" : "Messages"; color: app.textSecondary; font.pixelSize: 12 }
									SpinBox { id: sessionMessages; from: 1; to: 200; value: 20; editable: true }
									Item { Layout.fillWidth: true }
								}

                                Item { width: 1; height: 22 }
                                Rectangle { width: parent.width; height: 1; color: app.borderColor }
                                Item { width: 1; height: 26 }
                                RowLayout {
                                    visible: !mistMobile
                                    width: parent.width
                                    Text {
                                        text: mist.chinese ? "接收连接" : "Receive a connection"
                                        color: app.textPrimary
                                        font.pixelSize: 16
                                        font.weight: Font.DemiBold
                                    }
                                    Item { Layout.fillWidth: true }
                                    MistButton {
                                        text: mist.chinese ? "生成一次性密钥" : "Generate one-time key"
                                        onClicked: mist.generateKey(receiveKeepSwitch.checked, receiveTtlMs(), receiveMessageLimit())
                                    }
                                }
                                ColumnLayout {
                                    visible: mistMobile
                                    width: parent.width
                                    spacing: 12
                                    Text {
                                        Layout.fillWidth: true
                                        text: mist.chinese ? "接收连接" : "Receive a connection"
                                        color: app.textPrimary
                                        font.pixelSize: 16
                                        font.weight: Font.DemiBold
                                    }
                                    MistButton {
                                        Layout.fillWidth: true
                                        text: mist.chinese ? "生成一次性密钥" : "Generate one-time key"
                                        onClicked: mist.generateKey(receiveKeepSwitch.checked, receiveTtlMs(), receiveMessageLimit())
                                    }
                                }
                                Item { visible: !mistLite; width: 1; height: 12 }
                                ToggleRow {
                                    id: receiveKeepSwitch
									visible: !mistLite
                                    width: parent.width
                                    title: mist.chinese ? "允许保持会话" : "Allow persistent session"
                                    description: mist.chinese
                                        ? "这条规则由接收方决定。对方用您的 Live ID 或一次性密钥连接时都会遵循这里的设置。"
                                        : "This receiver-side rule applies when the other side connects with your Live ID or one-time key."
                                    dark: mist.darkMode
                                    reducedMotion: mist.reducedMotion
                                    onToggled: function(value) {
                                        checked = value
                                        app.publishReceivePolicy()
                                    }
                                }
								RowLayout {
									visible: !mistLite && receiveKeepSwitch.checked
									width: parent.width
									spacing: 10
									Text { text: mist.chinese ? "持续时长" : "Duration"; color: app.textSecondary; font.pixelSize: 12 }
									SpinBox {
                                        id: receiveSessionMinutes
                                        from: 1
                                        to: 60
                                        value: 10
                                        editable: true
                                        onValueModified: app.publishReceivePolicy()
                                    }
									Text { text: mist.chinese ? "分钟" : "min"; color: app.textSecondary; font.pixelSize: 12 }
									Item { Layout.preferredWidth: 12 }
									Text { text: mist.chinese ? "消息次数" : "Messages"; color: app.textSecondary; font.pixelSize: 12 }
									SpinBox {
                                        id: receiveSessionMessages
                                        from: 1
                                        to: 200
                                        value: 20
                                        editable: true
                                        onValueModified: app.publishReceivePolicy()
                                    }
									Item { Layout.fillWidth: true }
								}
                                Rectangle {
                                    visible: mist.oneTimeKey.length > 0
                                    width: parent.width
                                    height: visible ? 64 : 0
                                    color: "transparent"
                                    Text {
                                        anchors.left: parent.left
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width - copyKeyButton.width - 18
                                        text: mist.oneTimeKey
                                        color: app.accentText
                                        font.pixelSize: 15
                                        font.weight: Font.Medium
                                        elide: Text.ElideMiddle
                                    }
                                    IconButton {
                                        id: copyKeyButton
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        source: Qt.resolvedUrl("../icons/copy.svg")
                                        tip: mist.chinese ? "复制密钥" : "Copy key"
                                        onClicked: mist.copyText(mist.oneTimeKey)
                                    }
                                }

                                Rectangle {
                                    visible: mist.connected
                                    width: parent.width
                                    height: visible ? 76 : 0
                                    color: "transparent"
                                    border.width: 1
                                    border.color: app.success
                                    radius: 7
                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.margins: 14
                                        Rectangle {
                                            Layout.preferredWidth: 9
                                            Layout.preferredHeight: 9
                                            radius: 5
                                            color: app.success
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 3
                                            Text {
                                                text: mist.peerId
                                                color: app.textPrimary
                                                font.pixelSize: 14
                                                font.weight: Font.Medium
                                                elide: Text.ElideMiddle
                                            }
                                            Text {
                                                text: mist.keepChat
                                                    ? (mist.chinese ? "持续加密会话" : "Persistent encrypted session")
                                                    : (mist.chinese ? "一次性加密会话" : "One-shot encrypted session")
                                                color: app.textSecondary
                                                font.pixelSize: 11
                                            }
                                        }
                                        MistButton {
                                            primary: true
                                            text: mist.chinese ? "打开" : "Open"
                                            onClicked: app.section = 1
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Item {
                        id: sessionPage
                        ColumnLayout {
                            anchors.fill: parent
                            spacing: 0
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: visible ? 42 : 0
                                visible: mist.fileTransferStatus.length > 0
                                color: app.subtleBg
                                border.width: 0
                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 24
                                    anchors.rightMargin: 24
                                    spacing: 12
                                    Image {
                                        Layout.preferredWidth: 17
                                        Layout.preferredHeight: 17
                                        source: Qt.resolvedUrl("../icons/paperclip.svg")
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: mist.fileTransferStatus
                                        color: app.textSecondary
                                        font.pixelSize: 12
                                        elide: Text.ElideRight
                                    }
                                    ProgressBar {
                                        Layout.preferredWidth: 150
                                        from: 0
                                        to: 1
                                        value: mist.fileTransferProgress
                                        visible: mist.fileTransferring || mist.fileTransferProgress > 0
                                    }
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 66
                                color: "transparent"
                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 30
                                    anchors.rightMargin: 30
                                    Rectangle {
                                        Layout.preferredWidth: 34
                                        Layout.preferredHeight: 34
                                        radius: 17
                                        color: mist.connected ? app.success : app.subtleBg
                                        Text {
                                            anchors.centerIn: parent
                                            text: mist.connected ? "✓" : "–"
                                            color: "#ffffff"
                                            font.pixelSize: 15
                                        }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 1
                                        Text {
                                            text: mist.connected ? mist.peerId : (mist.chinese ? "没有活动会话" : "No active session")
                                            color: app.textPrimary
                                            font.pixelSize: 14
                                            font.weight: Font.Medium
                                            elide: Text.ElideMiddle
                                        }
                                        Text {
                                            text: mist.connected
                                                ? (mist.keepChat ? (mist.chinese ? "持续会话" : "Keep chat") : (mist.chinese ? "发送一次后断开" : "One message, then disconnect"))
                                                : (mist.chinese ? "从中继页发起连接" : "Start from Relay")
                                            color: app.textSecondary
                                            font.pixelSize: 11
                                        }
                                    }
                                    IconButton {
                                        visible: mist.connected
                                        source: Qt.resolvedUrl("../icons/trash.svg")
                                        tip: mist.chinese ? "结束并清空" : "Close and clear"
                                        onClicked: mist.clearSession()
                                    }
                                }
                                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: app.borderColor }
                            }

                            ListView {
                                id: messageList
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                model: mist.messages
                                spacing: 4
                                leftMargin: 30
                                rightMargin: 30
                                topMargin: 22
                                bottomMargin: 22
                                add: Transition {
                                    NumberAnimation { properties: "opacity,y"; from: 0; duration: mist.reducedMotion ? 0 : 180; easing.type: Easing.OutBack }
                                }
                                remove: Transition {
                                    NumberAnimation { property: "opacity"; to: 0; duration: mist.reducedMotion ? 0 : 220 }
                                }
                                delegate: ChatBubble {
                                    required property var model
                                    required property int index

                                    width: messageList.width - messageList.leftMargin - messageList.rightMargin
                                    messageText: model.text
                                    timeText: model.time
                                    outgoing: model.outgoing
                                    burn: model.burn
                                    burnSeconds: model.burnSeconds
                                    read: model.read
								revealed: model.revealed
                                    dark: mist.darkMode
                                    reducedMotion: mist.reducedMotion
                                    modelRow: index
                                    onExpired: function(row) { mist.messages.expire(row) }
								onRevealRequested: function(row) { mist.messages.reveal(row) }
                                }
                                Text {
                                    anchors.centerIn: parent
                                    visible: messageList.count === 0
                                    text: mist.connected
                                        ? (mist.chinese ? "会话已加密，开始发送消息" : "Session encrypted. Start a message.")
                                        : (mist.chinese ? "连接后消息将在这里出现" : "Messages appear here after you connect.")
                                    color: app.textSecondary
                                    font.pixelSize: 14
                                }
                                onCountChanged: positionViewAtEnd()
                            }

                            Rectangle {
                                Layout.fillWidth: true
								id: composer
								visible: !mistLite
								Layout.preferredHeight: mistLite ? 0 : 70
                                color: app.panelBg
                                border.width: 0
                                Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: app.borderColor }
                                RowLayout {
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.topMargin: 14
                                    anchors.leftMargin: 22
                                    anchors.rightMargin: 22
                                    spacing: 10
                                    IconButton {
                                        source: Qt.resolvedUrl("../icons/paperclip.svg")
                                        tip: mist.chinese ? "提供文件" : "Offer file"
                                        enabled: mist.connected && mist.keepChat && !mist.fileTransferring
                                        onClicked: sendFileDialog.open()
                                    }
                                    IconButton {
                                        source: Qt.resolvedUrl("../icons/zap.svg")
                                        tip: mist.chinese ? "阅后焚毁" : "Burn after read"
										selected: app.burnMode
										onClicked: {
											app.burnMode = !app.burnMode
											if (app.burnMode) burnPopup.open()
											else burnPopup.close()
										}
                                    }
                                    MistField {
                                        id: messageField
                                        Layout.fillWidth: true
                                        enabled: mist.connected
                                        placeholderText: mist.connected
                                            ? (app.burnMode ? (mist.chinese ? "这条消息将在阅读后消失" : "This message disappears after reading") : (mist.chinese ? "输入消息" : "Message"))
                                            : (mist.chinese ? "尚未连接" : "Not connected")
                                        onAccepted: {
                                            if (text.trim().length) {
                                                mist.sendMessage(text, app.burnMode, app.burnDurationSeconds())
                                                text = ""
                                            }
                                        }
                                    }
                                    IconButton {
                                        source: Qt.resolvedUrl("../icons/send.svg")
                                        tip: mist.chinese ? "发送" : "Send"
                                        enabled: mist.connected && messageField.text.trim().length > 0
                                        onClicked: {
                                            mist.sendMessage(messageField.text, app.burnMode, app.burnDurationSeconds())
                                            messageField.text = ""
                                        }
                                    }
                                }
								Popup {
									id: burnPopup
									parent: composer
									x: 58
									y: -68
									width: 270
									height: 58
									padding: 10
									closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
									background: Rectangle {
										radius: 7
										color: app.panelBg
										border.width: 1
										border.color: app.danger
									}
									contentItem: RowLayout {
										spacing: 8
										Text { text: mist.chinese ? "阅读后" : "After read"; color: app.danger; font.pixelSize: 12 }
										CompactSpinBox { id: burnSeconds; from: 5; to: 300; value: 30; Layout.preferredWidth: 112 }
										Text { text: mist.chinese ? "秒" : "sec"; color: app.textSecondary; font.pixelSize: 12 }
									}
								}
                            }
                        }
                    }

                    Item {
                        Flickable {
                            anchors.fill: parent
                            contentWidth: width
                            contentHeight: activityContent.height + 80
                            clip: true
                            Column {
                                id: activityContent
                                x: 46
                                y: 42
                                width: parent.width - 92
                                spacing: 0
                                Text {
                                    text: mist.chinese ? "临时活动" : "Temporary activity"
                                    color: app.textPrimary
                                    font.pixelSize: 22
                                    font.weight: Font.DemiBold
                                }
                                Text {
                                    width: parent.width
                                    topPadding: 8
                                    bottomPadding: 28
                                    text: mist.chinese
										? "这里显示当前连接、身份与传输状态。"
										: "Current connection, identity, and transfer status."
                                    color: app.textSecondary
                                    font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }
                                Repeater {
                                    model: [
                                        { title: mist.chinese ? "身份轮换" : "Identity rotation", value: mist.identitySeconds + "s", tone: app.accent },
                                        { title: mist.chinese ? "身份状态" : "Identity status", value: mist.online ? (mist.chinese ? "在线" : "Online") : (mist.chinese ? "离线" : "Offline"), tone: mist.online ? app.success : app.warning },
                                        { title: mist.chinese ? "会话" : "Session", value: mist.connected ? (mist.keepChat ? "Keep chat" : "One-shot") : (mist.chinese ? "无" : "None"), tone: mist.connected ? app.success : app.textSecondary },
                                        { title: mist.chinese ? "路线" : "Route", value: mist.routeModeLabel, tone: mist.routeMode === 2 ? app.warning : app.accent }
                                    ]
                                    Rectangle {
                                        required property var modelData
                                        width: activityContent.width
                                        height: 72
                                        color: "transparent"
                                        Rectangle {
                                            anchors.left: parent.left
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: 8
                                            height: 8
                                            radius: 4
                                            color: modelData.tone
                                        }
                                        Text {
                                            anchors.left: parent.left
                                            anchors.leftMargin: 24
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: modelData.title
                                            color: app.textPrimary
                                            font.pixelSize: 14
                                            font.weight: Font.Medium
                                        }
                                        Text {
                                            anchors.right: parent.right
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: modelData.value
                                            color: app.textSecondary
                                            font.pixelSize: 12
                                        }
                                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: app.borderColor }
                                    }
                                }
                            }
                        }
                    }

                    Item {
                        Flickable {
                            id: settingsFlick
                            anchors.fill: parent
                            contentWidth: width
                            contentHeight: settingsContent.height + 80
                            clip: true
                            Column {
                                id: settingsContent
                                x: 46
                                y: 42
                                width: parent.width - 92
                                spacing: 0
                                Text {
                                    text: mist.chinese ? "外观与行为" : "Appearance and behavior"
                                    color: app.textPrimary
                                    font.pixelSize: 22
                                    font.weight: Font.DemiBold
                                }
                                Item { width: 1; height: 24 }
                                ToggleRow {
                                    width: parent.width
                                    title: mist.chinese ? "暗色模式" : "Dark mode"
                                    description: mist.chinese ? "在亮色和暗色界面间平滑切换。" : "Crossfade between light and dark surfaces."
                                    checked: mist.darkMode
                                    dark: mist.darkMode
                                    reducedMotion: mist.reducedMotion
                                    onToggled: function(value) { mist.darkMode = value }
                                }
                                Rectangle { width: parent.width; height: 1; color: app.borderColor }
                                ToggleRow {
                                    width: parent.width
                                    title: mist.chinese ? "简体中文" : "Chinese interface"
                                    description: mist.chinese ? "关闭后显示 English。" : "Switch all interface text to 简体中文."
                                    checked: mist.chinese
                                    dark: mist.darkMode
                                    reducedMotion: mist.reducedMotion
                                    onToggled: function(value) { mist.chinese = value }
                                }
                                Rectangle { width: parent.width; height: 1; color: app.borderColor }
                                ToggleRow {
                                    width: parent.width
                                    title: mist.chinese ? "减少动态效果" : "Reduced motion"
                                    description: mist.chinese ? "关闭粒子移动、弹性进入和大幅位移。" : "Disable particle drift, spring entrances, and large movement."
                                    checked: mist.reducedMotion
                                    dark: mist.darkMode
                                    reducedMotion: mist.reducedMotion
                                    onToggled: function(value) { mist.reducedMotion = value }
                                }
                                RowLayout {
                                    width: parent.width
                                    spacing: 14
                                    MistButton {
                                        Layout.preferredWidth: 132
                                        text: mist.updateChecking
                                            ? (mist.chinese ? "正在检查版本" : "Checking...")
                                            : (mist.chinese ? "检查版本" : "Check version")
                                        enabled: !mist.updateChecking
                                        onClicked: mist.checkForUpdate()
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        Layout.alignment: Qt.AlignVCenter
                                        text: mist.chinese
                                            ? ("当前版本 " + mist.currentVersion + " · 最新版本 " + (mist.latestVersion.length > 0 ? mist.latestVersion : "未检查"))
                                            : ("Current " + mist.currentVersion + " · Latest " + (mist.latestVersion.length > 0 ? mist.latestVersion : "not checked"))
                                        color: app.textSecondary
                                        font.pixelSize: 13
                                        wrapMode: Text.WordWrap
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                }
                                Item { width: 1; height: 36 }
                                Text {
                                    text: mist.chinese ? "连接路线" : "Connection route"
                                    color: app.textPrimary
                                    font.pixelSize: 18
                                    font.weight: Font.DemiBold
                                }
                                Text {
                                    width: parent.width
                                    topPadding: 8
                                    bottomPadding: 14
                                    text: mist.routeModeDescription
                                    color: app.textSecondary
                                    font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }
                                GridLayout {
                                    width: parent.width
                                    columns: width < 560 ? 1 : 3
                                    columnSpacing: 10
                                    rowSpacing: 10
                                    MistButton {
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 44
                                        text: mist.chinese ? "P2P连接" : "P2P"
                                        primary: mist.routeMode === 0
                                        onClicked: mist.routeMode = 0
                                    }
                                    MistButton {
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 44
                                        text: mist.chinese ? "中继连接" : "Relay"
                                        primary: mist.routeMode === 1
                                        onClicked: mist.routeMode = 1
                                    }
                                    MistButton {
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: 44
                                        text: mist.chinese ? "经过Tor路由" : "Tor"
                                        primary: mist.routeMode === 2
                                        onClicked: mist.routeMode = 2
                                    }
                                }
                                Item { width: 1; height: 10 }
                                MistButton {
                                    width: Math.min(parent.width, 220)
                                    text: mist.chinese ? "学习不同模式的区别" : "Learn the differences"
                                    onClicked: mist.openRouteModeGuide()
                                }
                                Item { width: 1; height: 28 }
                                Text {
                                    text: mist.chinese ? "自定义中继服务器" : "Custom Relay URL"
                                    color: app.textPrimary
                                    font.pixelSize: 18
                                    font.weight: Font.DemiBold
                                }
                                Text {
                                    width: parent.width
                                    topPadding: 8
                                    bottomPadding: 14
                                    text: mist.chinese
                                        ? "输入你自己的 MIST 中继服务器地址，例如 203.0.113.10:18080 或 https://relay.example.com/mist-api。留空则使用官方服务器。"
                                        : "Enter your own MIST relay server, for example 203.0.113.10:18080 or https://relay.example.com/mist-api. Leave it blank to use the official relay."
                                    color: app.textSecondary
                                    font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }
                                MistButton {
                                    text: mist.chinese ? "部署自己的中继服务器" : "Deploy your own relay server"
                                    onClicked: mist.openRelayServerGuide()
                                }
                                TextField {
                                    id: customRelayInput
                                    width: parent.width
                                    text: mist.customRelayUrl
                                    placeholderText: mist.chinese ? "中继服务器地址（IP:端口）" : "Custom Relay URL (IP:port)"
                                    color: app.textPrimary
                                    placeholderTextColor: app.textSecondary
                                    selectByMouse: true
                                    inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase
                                    onEditingFinished: mist.customRelayUrl = text
                                    background: Rectangle {
                                        radius: 8
                                        color: mist.darkMode ? "#101417" : "#ffffff"
                                        border.width: 1
                                        border.color: customRelayInput.activeFocus ? app.accent : app.borderColor
                                    }
                                }
                                Rectangle {
                                    width: parent.width
                                    height: customRelayColumn.implicitHeight + 28
                                    radius: 8
                                    color: mist.darkMode ? "#151b1f" : "#ffffff"
                                    border.width: 1
                                    border.color: mist.customRelayState === 1 ? app.success : (mist.customRelayState === 0 ? app.danger : app.borderColor)
                                    Column {
                                        id: customRelayColumn
                                        x: 18
                                        y: 14
                                        width: parent.width - 36
                                        spacing: 12
                                        Row {
                                            width: parent.width
                                            spacing: 10
                                            Rectangle {
                                                width: 10
                                                height: 10
                                                radius: 5
                                                y: 5
                                                color: mist.customRelayState === 1 ? app.success : (mist.customRelayState === 0 ? app.danger : app.warning)
                                            }
                                            Text {
                                                width: parent.width - 20
                                                text: mist.customRelayStatus
                                                color: app.textPrimary
                                                font.pixelSize: 14
                                                font.weight: Font.Medium
                                                wrapMode: Text.WordWrap
                                            }
                                        }
                                        Text {
                                            width: parent.width
                                            text: mist.chinese
                                                ? "⚠️ 连接自定义中继将向目标服务器暴露你的真实公网 IP。如果你很在意匿名性，请确保也在本机启动全局代理，或与对方处于同一 VPN/内网下。"
                                                : "⚠️ Connecting to a custom relay exposes your real public IP to that server. If anonymity matters, run a global proxy locally or stay on the same VPN/LAN as the other party."
                                            color: app.warning
                                            font.pixelSize: 12
                                            lineHeight: 1.35
                                            wrapMode: Text.WordWrap
                                        }
                                        Flow {
                                            width: parent.width
                                            spacing: 10
                                            MistButton {
                                                text: mist.customRelayTesting
                                                    ? (mist.chinese ? "测试中" : "Testing")
                                                    : (mist.chinese ? "测试连接" : "Test")
                                                enabled: !mist.customRelayTesting
                                                onClicked: {
                                                    mist.customRelayUrl = customRelayInput.text
                                                    mist.testCustomRelay()
                                                }
                                            }
                                            MistButton {
                                                primary: true
                                                text: mist.chinese ? "保存并连接" : "Save and connect"
                                                onClicked: {
                                                    mist.customRelayUrl = customRelayInput.text
                                                    mist.applyCustomRelay()
                                                }
                                            }
                                            MistButton {
                                                text: mist.chinese ? "使用官方中继" : "Use official relay"
                                                onClicked: {
                                                    customRelayInput.text = ""
                                                    mist.useOfficialRelay()
                                                }
                                            }
                                        }
                                    }
                                }
                                Item { width: 1; height: 36 }
                                Text {
                                    text: mist.chinese ? "代理 / VPN" : "Proxy / VPN"
                                    color: app.textPrimary
                                    font.pixelSize: 18
                                    font.weight: Font.DemiBold
                                }
                                Text {
                                    width: parent.width
                                    topPadding: 8
                                    bottomPadding: 14
                                    text: mist.chinese
                                        ? "MIST 会在每次打开时检测系统代理、代理环境变量和常见 VPN/隧道网卡。检测不到时，联网启动会等待您的确认。"
                                        : "MIST checks system proxies, proxy environment variables, and common VPN/tunnel adapters on every launch. Without a match, network startup waits for your confirmation."
                                    color: app.textSecondary
                                    font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }
                                Rectangle {
                                    id: proxyConfigBlock
                                    width: parent.width
                                    height: proxyConfigColumn.implicitHeight + 36
                                    radius: 8
                                    color: mist.darkMode ? "#151b1f" : "#ffffff"
                                    border.width: 1
                                    border.color: mist.proxyOrVpnDetected ? app.success : app.warning
                                    Column {
                                        id: proxyConfigColumn
                                        x: 20
                                        y: 18
                                        width: parent.width - 40
                                        spacing: 12
                                        Row {
                                            width: parent.width
                                            spacing: 10
                                            Rectangle {
                                                width: 10
                                                height: 10
                                                radius: 5
                                                y: 5
                                                color: mist.proxyOrVpnDetected ? app.success : app.warning
                                            }
                                            Text {
                                                width: parent.width - 20
                                                text: mist.networkPrivacyStatus
                                                color: app.textPrimary
                                                font.pixelSize: 14
                                                font.weight: Font.Medium
                                                wrapMode: Text.WordWrap
                                            }
                                        }
                                        Text {
                                            width: parent.width
                                            text: mist.chinese
                                                ? "配置代理或 VPN 可以减少本机真实网络出口直接暴露给公共网络的机会，并让 MIST 的中继访问路径更可控。"
                                                : "A proxy or VPN can reduce direct exposure of your local network exit and make the relay path more predictable."
                                            color: app.textSecondary
                                            font.pixelSize: 12
                                            lineHeight: 1.35
                                            wrapMode: Text.WordWrap
                                        }
                                        Flow {
                                            width: parent.width
                                            spacing: 10
                                            MistButton {
                                                text: mist.chinese ? "重新检测" : "Check again"
                                                onClicked: mist.refreshNetworkPrivacyState()
                                            }
                                            MistButton {
                                                text: mist.chinese ? "系统代理/VPN设置" : "System proxy/VPN"
                                                onClicked: mist.openSystemProxySettings()
                                            }
                                            MistButton {
                                                text: mist.chinese ? "学习配置代理" : "Learn setup"
                                                onClicked: mist.openProxyGuide()
                                            }
                                            MistButton {
                                                visible: mist.networkPrivacyConfirmationRequired
                                                primary: true
                                                text: mist.chinese ? "已了解，继续运行" : "Continue anyway"
                                                onClicked: mist.confirmUnproxiedRun()
                                            }
                                        }
                                    }
                                }
                                Item { width: 1; height: 36 }
                                Text {
                                    text: mist.chinese ? "身份验证" : "Authenticator"
                                    color: app.textPrimary
                                    font.pixelSize: 18
                                    font.weight: Font.DemiBold
                                }
                                Text {
                                    width: parent.width
                                    topPadding: 8
                                    bottomPadding: 18
                                    text: mist.bound
                                        ? (mist.chinese ? "已绑定 6 位、30 秒轮换的 TOTP 验证器。" : "A 6-digit, 30-second TOTP authenticator is bound.")
                                        : (mist.chinese ? "尚未绑定验证器。" : "No authenticator is bound.")
                                    color: app.textSecondary
                                    font.pixelSize: 13
                                    wrapMode: Text.WordWrap
                                }
                                Row {
                                    spacing: 10
                                    MistButton {
                                        text: mist.chinese ? "查看绑定" : "View binding"
                                        onClicked: bindDialog.open()
                                    }
                                    MistButton {
                                        dangerStyle: true
                                        text: mist.chinese ? "更换绑定" : "Replace binding"
                                        onClicked: resetDialog.open()
                                    }
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: mistMobile ? 72 : 0
                    visible: mistMobile
                    color: app.panelBg
                    Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: app.borderColor }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        anchors.topMargin: 6
                        anchors.bottomMargin: 6
                        spacing: 4
                        MobileNavButton {
                            navIndex: 0
                            source: Qt.resolvedUrl("../icons/home.svg")
                            label: mist.chinese ? "中继" : "Relay"
                        }
                        MobileNavButton {
                            navIndex: 1
                            source: Qt.resolvedUrl("../icons/activity.svg")
                            label: mist.chinese ? "会话" : "Chat"
                        }
                        MobileNavButton {
                            navIndex: 2
                            source: Qt.resolvedUrl("../icons/shield.svg")
                            label: mist.chinese ? "状态" : "Status"
                        }
                        MobileNavButton {
                            navIndex: 3
                            source: Qt.resolvedUrl("../icons/settings.svg")
                            label: mist.chinese ? "设置" : "Settings"
                        }
                    }
                }

                ParallelAnimation {
                    id: pageEntrance
                    NumberAnimation { target: pageStack; property: "opacity"; from: 0.56; to: 1; duration: 220; easing.type: Easing.OutCubic }
                    NumberAnimation { target: pageStack; property: "x"; from: 14; to: 0; duration: 220; easing.type: Easing.OutCubic }
                }
            }
        }

        Rectangle {
            Layout.preferredWidth: app.compact ? 0 : 318
            Layout.fillHeight: true
            visible: !app.compact
            color: app.panelBg

            Behavior on color {
                enabled: !mist.reducedMotion
                ColorAnimation { duration: 300 }
            }

            Rectangle { anchors.left: parent.left; width: 1; height: parent.height; color: app.borderColor }
            Column {
                anchors.fill: parent
                anchors.margins: 28
                spacing: 0
                Text {
                    text: mist.chinese ? "连接状态" : "CONNECTION"
                    color: app.textSecondary
                    font.pixelSize: 10
                    font.weight: Font.Medium
                }
                Item { width: 1; height: 18 }
                Row {
                    spacing: 10
                    Rectangle {
                        width: 10
                        height: 10
                        radius: 5
                        color: mist.connected ? app.success : (mist.online ? app.accent : app.warning)
                    }
                    Text {
                        text: mist.connected
                            ? (mist.chinese ? "端到端加密会话" : "End-to-end encrypted")
                            : (mist.online ? (mist.chinese ? "等待连接" : "Ready for connection") : (mist.chinese ? "正在上线" : "Going online"))
                        color: app.textPrimary
                        font.pixelSize: 13
                        font.weight: Font.Medium
                    }
                }
                Item { width: 1; height: 28 }
                Rectangle { width: parent.width; height: 1; color: app.borderColor }
                Item { width: 1; height: 26 }
                Text { text: "X25519"; color: app.textPrimary; font.pixelSize: 13; font.weight: Font.Medium }
                Text { text: mist.chinese ? "密钥协商" : "Key agreement"; color: app.textSecondary; font.pixelSize: 11 }
                Item { width: 1; height: 18 }
                Text { text: "AES-256-GCM"; color: app.textPrimary; font.pixelSize: 13; font.weight: Font.Medium }
                Text { text: mist.chinese ? "消息加密" : "Message encryption"; color: app.textSecondary; font.pixelSize: 11 }
                Item { width: 1; height: 18 }
                Text { text: "TOTP · SHA-1 · 6"; color: app.textPrimary; font.pixelSize: 13; font.weight: Font.Medium }
                Text { text: mist.chinese ? "30 秒身份窗口" : "30-second identity window"; color: app.textSecondary; font.pixelSize: 11 }
                Item { width: 1; height: 28 }
                Rectangle { width: parent.width; height: 1; color: app.borderColor }
                Item { width: 1; height: 24 }
                Text {
                    width: parent.width
                    text: mist.chinese
						? "服务端仅中继密文信封；未设置阅后即焚的消息会保留到您主动清空。"
						: "The relay only handles ciphertext envelopes. Messages without burn-after-read remain until you clear them."
                    color: app.textSecondary
                    font.pixelSize: 12
                    lineHeight: 1.35
                    wrapMode: Text.WordWrap
                }
            }
        }
    }

    Popup {
        id: privacyPromptDialog
        width: Math.min(520, app.width - 48)
        height: 312
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        closePolicy: Popup.NoAutoClose
        padding: 0
        background: Rectangle {
            radius: 8
            color: app.panelBg
            border.width: 1
            border.color: app.warning
        }
        enter: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: mist.reducedMotion ? 0 : 180 }
                NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: mist.reducedMotion ? 0 : 240; easing.type: Easing.OutBack }
            }
        }
        contentItem: Column {
            leftPadding: 30
            rightPadding: 30
            topPadding: 28
            spacing: 14
            Text {
                width: parent.width - 60
                text: mist.chinese ? "您似乎没有配置代理/VPN" : "No proxy or VPN detected"
                color: app.textPrimary
                font.pixelSize: 21
                font.weight: Font.DemiBold
                wrapMode: Text.WordWrap
            }
            Text {
                width: parent.width - 60
                text: mist.chinese
                    ? "是否要在此环境下运行 MIST？当前检测结果：" + mist.networkPrivacyStatus
                    : "Do you want to run MIST in this environment? Current check: " + mist.networkPrivacyStatus
                color: app.textSecondary
                font.pixelSize: 13
                lineHeight: 1.35
                wrapMode: Text.WordWrap
            }
            Item { width: 1; height: 4 }
            Flow {
                width: parent.width - 60
                spacing: 10
                MistButton {
                    primary: true
                    text: mist.chinese ? "确认" : "Confirm"
                    onClicked: {
                        privacyPromptHandled = true
                        privacyPromptDialog.close()
                        privacyWarningDialog.open()
                    }
                }
                MistButton {
                    text: mist.chinese ? "配置代理" : "Configure proxy"
                    onClicked: {
                        privacyPromptHandled = true
                        app.jumpToProxySettings()
                    }
                }
                MistButton {
                    text: mist.chinese ? "我想学习如何配置代理" : "Learn setup"
                    onClicked: {
                        privacyPromptHandled = true
                        app.learnProxySetup()
                    }
                }
            }
        }
    }

    Popup {
        id: privacyWarningDialog
        width: Math.min(540, app.width - 48)
        height: 352
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        closePolicy: Popup.NoAutoClose
        padding: 0
        background: Rectangle {
            radius: 8
            color: app.panelBg
            border.width: 1
            border.color: app.danger
        }
        enter: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: mist.reducedMotion ? 0 : 180 }
                NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: mist.reducedMotion ? 0 : 240; easing.type: Easing.OutBack }
            }
        }
        contentItem: Column {
            leftPadding: 30
            rightPadding: 30
            topPadding: 28
            spacing: 14
            Text {
                width: parent.width - 60
                text: mist.chinese ? "请再次确认无代理环境" : "Confirm unproxied environment"
                color: app.textPrimary
                font.pixelSize: 21
                font.weight: Font.DemiBold
                wrapMode: Text.WordWrap
            }
            Text {
                width: parent.width - 60
                text: mist.chinese
                    ? "在没有代理或 VPN 的网络环境下，您的真实网络出口可能更容易暴露，MIST 不能为您的隐私提供最佳保障。配置代理或 VPN 有助于隐藏真实出口、降低网络侧关联风险，并让连接路径更稳定可控。"
                    : "Without a proxy or VPN, your real network exit may be easier to expose, so MIST cannot provide its best privacy posture. A proxy or VPN helps hide the exit, reduce network-side correlation risk, and keep the route more controlled."
                color: app.textSecondary
                font.pixelSize: 13
                lineHeight: 1.35
                wrapMode: Text.WordWrap
            }
            Item { width: 1; height: 4 }
            Flow {
                width: parent.width - 60
                spacing: 10
                MistButton {
                    primary: true
                    text: mist.chinese ? "确认" : "Confirm"
                    onClicked: {
                        privacyWarningDialog.close()
                        mist.confirmUnproxiedRun()
                    }
                }
                MistButton {
                    text: mist.chinese ? "配置代理" : "Configure proxy"
                    onClicked: app.jumpToProxySettings()
                }
                MistButton {
                    text: mist.chinese ? "我想学习如何配置代理" : "Learn setup"
                    onClicked: app.learnProxySetup()
                }
            }
        }
    }

    Popup {
        id: bindDialog
        width: Math.min(520, app.width - 48)
        height: 610
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        closePolicy: mist.bound ? Popup.CloseOnEscape | Popup.CloseOnPressOutside : Popup.NoAutoClose
        onOpened: {
            totpCode.text = ""
            totpCode.forceActiveFocus()
        }
        padding: 0
        background: Rectangle {
            radius: 8
            color: app.panelBg
            border.width: 1
            border.color: app.borderColor
        }
        enter: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: mist.reducedMotion ? 0 : 220 }
                NumberAnimation { property: "scale"; from: 0.96; to: 1; duration: mist.reducedMotion ? 0 : 260; easing.type: Easing.OutBack }
            }
        }
        contentItem: Column {
            leftPadding: 34
            rightPadding: 34
            topPadding: 30
            spacing: 14
            Text {
                text: mist.chinese ? "绑定验证器" : "Bind authenticator"
                color: app.textPrimary
                font.pixelSize: 22
                font.weight: Font.DemiBold
            }
            Text {
                width: parent.width - 68
                text: mist.chinese
                    ? "使用 Ente Auth、Google Authenticator 或兼容应用扫码。"
                    : "Scan with Ente Auth, Google Authenticator, or another compatible app."
                color: app.textSecondary
                font.pixelSize: 13
                wrapMode: Text.WordWrap
            }
            Image {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 226
                height: 226
                source: mist.totpQrSource
                cache: false
                fillMode: Image.PreserveAspectFit
            }
            Text {
                width: parent.width - 68
                text: mist.totpSecret
                color: app.accentText
                font.pixelSize: 13
                font.weight: Font.Medium
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WrapAnywhere
            }
            MistButton {
                anchors.horizontalCenter: parent.horizontalCenter
                text: mist.chinese ? "复制手动密钥" : "Copy manual key"
                onClicked: mist.copyText(mist.totpSecret)
            }
            MistField {
                id: totpCode
                visible: !mist.bound
                width: parent.width - 68
                anchors.horizontalCenter: parent.horizontalCenter
                placeholderText: mist.chinese ? "输入当前 6 位代码" : "Enter current 6-digit code"
                inputMethodHints: Qt.ImhDigitsOnly
                maximumLength: 6
                horizontalAlignment: Text.AlignHCenter
                onAccepted: mist.confirmTotp(text)
            }
            MistButton {
                visible: !mist.bound
                width: parent.width - 68
                anchors.horizontalCenter: parent.horizontalCenter
                primary: true
                enabled: totpCode.text.length === 6 && !mist.busy
                text: mist.chinese ? "验证并绑定" : "Verify and bind"
                onClicked: mist.confirmTotp(totpCode.text)
            }
            MistButton {
                visible: mist.bound
                width: parent.width - 68
                anchors.horizontalCenter: parent.horizontalCenter
                text: mist.chinese ? "关闭" : "Close"
                onClicked: bindDialog.close()
            }
        }
    }

    FileDialog {
        id: sendFileDialog
        title: mist.chinese ? "选择要提供的文件" : "Choose a file to offer"
        fileMode: FileDialog.OpenFile
        onAccepted: mist.offerFile(selectedFile)
    }

    FolderDialog {
        id: receiveFolderDialog
        title: mist.chinese ? "选择保存位置" : "Choose download folder"
        onAccepted: mist.acceptFile(selectedFolder)
    }

    Popup {
        id: fileOfferDialog
        width: Math.min(470, app.width - 48)
        height: 300
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        visible: mist.fileOfferVisible
        closePolicy: Popup.NoAutoClose
        padding: 0
        background: Rectangle {
            radius: 8
            color: app.panelBg
            border.width: 1
            border.color: app.borderColor
        }
        enter: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: mist.reducedMotion ? 0 : 180 }
                NumberAnimation { property: "scale"; from: 0.94; to: 1; duration: mist.reducedMotion ? 0 : 260; easing.type: Easing.OutBack }
            }
        }
        contentItem: Column {
            leftPadding: 30
            rightPadding: 30
            topPadding: 28
            spacing: 14
            Rectangle {
                width: 44
                height: 44
                radius: 22
                color: app.accent
                Image {
                    anchors.centerIn: parent
                    width: 20
                    height: 20
                    source: Qt.resolvedUrl("../icons/paperclip.svg")
                }
            }
            Text {
                text: mist.chinese ? "收到文件提取邀请" : "File available from peer"
                color: app.textPrimary
                font.pixelSize: 20
                font.weight: Font.DemiBold
            }
            Text {
                width: parent.width - 60
                text: mist.fileName
                color: app.textPrimary
                font.pixelSize: 14
                font.weight: Font.Medium
                elide: Text.ElideMiddle
            }
            Text {
                width: parent.width - 60
                text: mist.fileSizeText + "  ·  " + (mist.chinese ? "端到端加密 · 完整性校验" : "End-to-end encrypted · Integrity checked")
                color: app.textSecondary
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }
            Row {
                anchors.right: parent.right
                anchors.rightMargin: 30
                spacing: 10
                MistButton {
                    text: mist.chinese ? "拒绝" : "Decline"
                    onClicked: mist.declineFile()
                }
                MistButton {
                    primary: true
                    text: mist.chinese ? "提取文件" : "Download"
                    onClicked: receiveFolderDialog.open()
                }
            }
        }
    }

    Rectangle {
		anchors.fill: parent
		z: 90
		visible: mist.captureProtected && !app.active
		color: mist.darkMode ? "#101417" : "#f7f9fa"
		Canvas {
			anchors.fill: parent
			onPaint: {
				var ctx = getContext("2d")
				for (var y = 0; y < height; y += 10) {
					for (var x = 0; x < width; x += 10) {
						ctx.globalAlpha = 0.08 + ((x * 7 + y * 11) % 9) * 0.012
						ctx.fillStyle = (x + y) % 30 === 0 ? app.accent : app.textSecondary
						ctx.fillRect(x, y, 2, 2)
					}
				}
				ctx.globalAlpha = 1
			}
			Component.onCompleted: requestPaint()
		}
		Text {
			anchors.centerIn: parent
			text: mist.chinese ? "受保护内容" : "Protected content"
			color: app.textSecondary
			font.pixelSize: 15
			font.weight: Font.Medium
		}
	}

	Rectangle {
		anchors.fill: parent
		z: 100
		visible: mist.updateRequired
		color: app.appBg
		Column {
			anchors.centerIn: parent
			width: Math.min(420, app.width - 56)
			spacing: 16
			Text {
				width: parent.width
				text: mist.chinese ? "MIST 更新" : "MIST update"
				color: app.textPrimary
				font.pixelSize: 24
				font.weight: Font.DemiBold
				horizontalAlignment: Text.AlignHCenter
			}
			Text {
				width: parent.width
				text: mist.updateStatus
				color: app.textSecondary
				font.pixelSize: 13
				wrapMode: Text.WordWrap
				horizontalAlignment: Text.AlignHCenter
			}
			ProgressBar {
				width: parent.width
				from: 0
				to: 1
				value: mist.updateProgress
			}
			MistButton {
				anchors.horizontalCenter: parent.horizontalCenter
				primary: true
				text: mist.chinese ? "下载并安装 " + mist.latestVersion : "Download and install " + mist.latestVersion
				onClicked: mist.installUpdate()
			}
		}
	}

    Popup {
        id: incomingDialog
        width: Math.min(460, app.width - 48)
        height: 292
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        visible: mist.incomingVisible
        closePolicy: Popup.NoAutoClose
        padding: 0
        background: Rectangle {
            radius: 8
            color: app.panelBg
            border.width: 1
            border.color: app.borderColor
        }
        enter: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: mist.reducedMotion ? 0 : 180 }
                NumberAnimation { property: "scale"; from: 0.94; to: 1; duration: mist.reducedMotion ? 0 : 260; easing.type: Easing.OutBack }
            }
        }
        contentItem: Column {
            leftPadding: 30
            rightPadding: 30
            topPadding: 28
            spacing: 14
            Rectangle {
                width: 44
                height: 44
                radius: 22
                color: app.accent
                Image { anchors.centerIn: parent; width: 20; height: 20; source: Qt.resolvedUrl("../icons/key.svg") }
            }
            Text {
                text: mist.chinese ? "新的连接请求" : "New connection request"
                color: app.textPrimary
                font.pixelSize: 20
                font.weight: Font.DemiBold
            }
            Text {
                width: parent.width - 60
                text: mist.incomingPeer
                color: app.accentText
                font.pixelSize: 14
                font.weight: Font.Medium
                elide: Text.ElideMiddle
            }
            Text {
                width: parent.width - 60
                text: mist.chinese ? "接受后双方将建立端到端加密会话。" : "Accept to establish an end-to-end encrypted session."
                color: app.textSecondary
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }
            Row {
                anchors.right: parent.right
                anchors.rightMargin: 30
                spacing: 10
                MistButton { text: mist.chinese ? "拒绝" : "Decline"; onClicked: mist.declineIncoming() }
                MistButton { primary: true; text: mist.chinese ? "接受" : "Accept"; onClicked: mist.acceptIncoming() }
            }
        }
    }

    Popup {
        id: emergencyDialog
        width: Math.min(450, app.width - 48)
        height: 246
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 0
        background: Rectangle {
            radius: 8
            color: app.panelBg
            border.width: 1
            border.color: app.danger
        }
        contentItem: Column {
            leftPadding: 30
            rightPadding: 30
            topPadding: 28
            spacing: 15
            Text {
                text: mist.chinese ? "紧急停止所有连接？" : "Stop all connections?"
                color: app.textPrimary
                font.pixelSize: 20
                font.weight: Font.DemiBold
            }
            Text {
                width: parent.width - 60
                text: mist.chinese
                    ? "当前身份和会话将立即失效，未发送内容会被清空。"
                    : "The current identity and sessions will be invalidated immediately. Unsent content is cleared."
                color: app.textSecondary
                font.pixelSize: 13
                wrapMode: Text.WordWrap
            }
            Row {
                anchors.right: parent.right
                anchors.rightMargin: 30
                spacing: 10
                MistButton { text: mist.chinese ? "取消" : "Cancel"; onClicked: emergencyDialog.close() }
                MistButton {
                    dangerStyle: true
                    text: mist.chinese ? "立即停止" : "Stop now"
                    onClicked: {
                        particles.burst()
                        mist.emergencyStop()
                        emergencyDialog.close()
                    }
                }
            }
        }
    }

    Popup {
        id: resetDialog
        width: Math.min(420, app.width - 48)
        height: 220
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 0
        background: Rectangle {
            radius: 8
            color: app.panelBg
            border.width: 1
            border.color: app.borderColor
        }
        contentItem: Column {
            leftPadding: 28
            rightPadding: 28
            topPadding: 26
            spacing: 16
            Text {
                text: mist.chinese ? "更换验证器绑定" : "Replace authenticator"
                color: app.textPrimary
                font.pixelSize: 19
                font.weight: Font.DemiBold
            }
            Text {
                width: parent.width - 56
                text: mist.chinese ? "现有实时身份会立即失效。" : "The current live identity will be invalidated."
                color: app.textSecondary
                font.pixelSize: 13
                wrapMode: Text.WordWrap
            }
            Row {
                anchors.right: parent.right
                anchors.rightMargin: 28
                spacing: 10
                MistButton { text: mist.chinese ? "取消" : "Cancel"; onClicked: resetDialog.close() }
                MistButton {
                    dangerStyle: true
                    text: mist.chinese ? "更换" : "Replace"
                    onClicked: {
                        mist.resetTotp()
                        resetDialog.close()
                    }
                }
            }
        }
    }

    Rectangle {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: mistMobile ? 88 : 24
        width: Math.min(parent.width - (mistMobile ? 56 : 48), 420, toastText.implicitWidth + 44)
        height: Math.max(44, toastText.implicitHeight + 22)
        radius: 7
        color: mist.darkMode ? "#ffffff" : "#171c20"
        visible: mist.toast.length > 0
        opacity: visible ? 1 : 0
        z: 20
        Text {
            id: toastText
            anchors.centerIn: parent
            width: parent.width - 28
            text: mist.toast
            color: mist.darkMode ? "#171c20" : "#ffffff"
            font.pixelSize: 13
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            maximumLineCount: 2
            elide: Text.ElideRight
        }
        Behavior on opacity {
            enabled: !mist.reducedMotion
            NumberAnimation { duration: 180 }
        }
    }

    SequentialAnimation {
        id: liveIdSwap
        NumberAnimation { target: liveIdText; property: "opacity"; to: 0; duration: mist.reducedMotion ? 0 : 80 }
        PropertyAction { target: liveIdText; property: "y"; value: 22 }
        ParallelAnimation {
            NumberAnimation { target: liveIdText; property: "opacity"; to: 1; duration: mist.reducedMotion ? 0 : 180 }
            NumberAnimation { target: liveIdText; property: "y"; to: 12; duration: mist.reducedMotion ? 0 : 220; easing.type: Easing.OutBack }
        }
    }
    Connections {
        target: mist
        function onIdentityChanged() {
            if (!mist.reducedMotion && liveIdText)
                liveIdSwap.restart()
        }
    }

    Component.onCompleted: {
        if (!app.openPrivacyPromptIfNeeded())
            app.openBindingIfReady(false)
    }
}
