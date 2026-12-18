pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: panel
    required property var sceneData
    readonly property var ui: sceneData.ui
    readonly property var cfg: sceneData.cfg
    readonly property var keys: ui.keyboard
    readonly property bool busy: ui.phase === "Authenticating"
    readonly property bool failed: ui.phase === "AuthenticationFailed"
    readonly property bool success: sceneData.success
    readonly property int speed: sceneData.duration
    property real offset: 0
    width: 354
    height: 56
    onFailedChanged: {
        if (failed && speed)
            shake.restart();
        else {
            shake.stop();
            offset = 0;
        }
    }
    SequentialAnimation {
        id: shake
        NumberAnimation {
            target: panel
            property: "offset"
            to: -7
            duration: 65
        }
        NumberAnimation {
            target: panel
            property: "offset"
            to: 6
            duration: 90
        }
        NumberAnimation {
            target: panel
            property: "offset"
            to: -3
            duration: 85
        }
        NumberAnimation {
            target: panel
            property: "offset"
            to: 0
            duration: 80
        }
    }
    component Label: Text {
        color: "white"
        font.family: panel.cfg.font_family
        font.pixelSize: 16
        textFormat: Text.PlainText
    }
    Label {
        anchors.horizontalCenter: parent.horizontalCenter
        visible: panel.cfg.show_username
        y: -54
        font.pixelSize: 21
        font.weight: Font.Medium
        width: 440
        elide: Text.ElideRight
        horizontalAlignment: Text.AlignHCenter
        text: panel.cfg.user
    }
    Rectangle {
        id: field
        anchors.centerIn: parent
        anchors.horizontalCenterOffset: panel.offset
        width: panel.success ? 56 : 354
        height: 56
        radius: panel.success ? 28 : panel.cfg.corner_radius
        color: panel.success ? "#154b50" : "#db0a162c"
        border.color: panel.success ? "#8fffe0" : panel.failed ? "#ff989f" : Qt.lighter(panel.cfg.accent_color, 1.22)
        border.width: 2
        Behavior on width {
            NumberAnimation {
                duration: panel.speed
                easing.type: Easing.InOutCubic
            }
        }
        Behavior on radius {
            NumberAnimation {
                duration: panel.speed
            }
        }
        Behavior on border.color {
            ColorAnimation {
                duration: panel.speed / 2
            }
        }
        Label {
            x: 20
            anchors.verticalCenter: parent.verticalCenter
            color: "#cedbed"
            text: panel.busy ? "Checking…" : "Password"
            visible: !panel.success && panel.ui.dots === 0
        }
        Row {
            x: 22
            y: 24
            spacing: 9
            Repeater {
                model: panel.ui.dots
                Rectangle {
                    id: dot
                    width: 9
                    height: 9
                    radius: 5
                    color: "white"
                    Component.onCompleted: if (panel.speed)
                        pop.start()
                    NumberAnimation {
                        id: pop
                        target: dot
                        property: "scale"
                        from: .1
                        to: 1
                        duration: 100
                        easing.type: Easing.OutCubic
                    }
                }
            }
        }
        Rectangle {
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            width: 40
            height: 40
            radius: Math.max(3, panel.cfg.corner_radius - 5)
            color: panel.keys.hover ? panel.cfg.accent_color : Qt.darker(panel.cfg.accent_color, 1.24)
            visible: !panel.success
            scale: panel.keys.pressed ? .92 : 1
            Behavior on scale {
                NumberAnimation {
                    duration: panel.speed / 4
                }
            }
            Behavior on color {
                ColorAnimation {
                    duration: panel.speed / 3
                }
            }
            Label {
                anchors.centerIn: parent
                visible: !panel.busy
                text: "→"
                font.pixelSize: 24
            }
            Item {
                anchors.centerIn: parent
                visible: panel.busy
                Repeater {
                    model: 8
                    Rectangle {
                        required property int index
                        x: 10 * Math.cos(index * Math.PI / 4) - 2
                        y: 10 * Math.sin(index * Math.PI / 4) - 2
                        width: 4
                        height: 4
                        radius: 2
                        color: "white"
                        opacity: (index + 1) / 8
                    }
                }
                RotationAnimation on rotation {
                    from: 0
                    to: 360
                    duration: 800
                    loops: Animation.Infinite
                    running: panel.busy && panel.speed > 0
                }
            }
        }
        Label {
            anchors.centerIn: parent
            text: "✓"
            font.pixelSize: 28
            color: "#9fffe1"
            opacity: panel.success ? 1 : 0
            Behavior on opacity {
                NumberAnimation {
                    duration: panel.speed
                }
            }
        }
    }
    Label {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 72
        color: panel.failed ? "#ffc0c5" : "white"
        text: panel.failed ? "Incorrect password. Try again." : panel.success ? "Unlocked" : panel.keys.caps ? "Caps Lock is on" : ""
    }
}
