pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects

Item {
    id: scene
    required property var ui
    required property bool active
    required property url sourceImage
    readonly property var cfg: ui.cfg
    readonly property var status: ui.systemStatus
    readonly property bool motion: cfg.animations_enabled && !cfg.reduced_motion
    readonly property int duration: motion ? cfg.transition_duration : 0
    readonly property bool success: ui.phase === "AuthenticationSucceeded" || ui.phase === "Unlocking"
    readonly property bool editing: active && !["LockedIdle", "ReturningToIdle", "Recovery"].includes(ui.phase)
    readonly property real unit: Math.max(.01, Math.min(height / 720, width / 560, Math.sqrt(width * height / 921600)))
    property real shift: editing ? 1 : 0
    Behavior on shift {
        NumberAnimation {
            duration: scene.duration
            easing.type: Easing.InOutCubic
        }
    }
    clip: true
    Rectangle {
        anchors.fill: parent
        color: "#07172f"
    }
    Image {
        id: photo
        anchors.fill: parent
        asynchronous: true
        source: scene.cfg.background_mode === "solid" ? "" : scene.sourceImage
        fillMode: scene.cfg.background_mode === "fit" ? Image.PreserveAspectFit : Image.PreserveAspectCrop
        opacity: status === Image.Ready ? 1 : 0
        Behavior on opacity {
            NumberAnimation {
                duration: scene.duration
            }
        }
    }
    MultiEffect {
        anchors.fill: photo
        source: photo
        visible: scene.cfg.blur_enabled && !scene.ui.software && opacity > 0
        opacity: scene.shift
        blurEnabled: true
        blurMax: 32
        blur: scene.cfg.blur_radius / 32
        autoPaddingEnabled: false
    }
    Rectangle {
        anchors.fill: parent
        color: "#030e23"
        opacity: scene.cfg.dim_opacity + (scene.cfg.authentication_dim_opacity - scene.cfg.dim_opacity) * scene.shift
    }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop {
                position: 0
                color: "#99030b22"
            }
            GradientStop {
                position: .16
                color: "transparent"
            }
            GradientStop {
                position: .79
                color: "transparent"
            }
            GradientStop {
                position: 1
                color: "#77030b22"
            }
        }
    }
    component Label: Text {
        color: "white"
        font.family: scene.cfg.font_family
        font.pixelSize: 15
        textFormat: Text.PlainText
        style: Text.Raised
        styleColor: "#55000b1d"
    }
    Item {
        id: content
        scale: scene.unit
        anchors.centerIn: parent
        width: scene.width / scale
        height: scene.height / scale
        opacity: scene.ui.phase === "Unlocking" ? 0 : 1
        Behavior on opacity {
            NumberAnimation {
                duration: scene.duration
            }
        }
        Row {
            x: 34
            y: 28
            spacing: 10
            Item {
                width: 18
                height: 22
                Rectangle {
                    x: scene.success ? 10 : 4
                    y: 1
                    width: 10
                    height: 15
                    color: "transparent"
                    radius: 5
                    border.color: "white"
                    border.width: 2
                    Behavior on x {
                        NumberAnimation {
                            duration: scene.duration / 2
                        }
                    }
                }
                Rectangle {
                    y: 9
                    width: 18
                    height: 12
                    radius: 3
                    color: "#172645"
                    border.color: "white"
                    border.width: 2
                }
            }
            Label {
                text: scene.success ? "Unlocked" : "Locked"
            }
        }
        Row {
            anchors.right: parent.right
            anchors.rightMargin: 34
            y: 28
            spacing: 16
            Label {
                visible: scene.cfg.show_keyboard_layout && text.length > 0
                text: scene.ui.keyboard.layout || ""
                width: Math.min(implicitWidth, 155)
                elide: Text.ElideRight
            }
            Row {
                visible: scene.cfg.show_network && scene.status.link !== undefined
                spacing: 2
                Repeater {
                    model: 4
                    Rectangle {
                        required property int index
                        width: 3
                        height: 5 + index * 4
                        y: 19 - height
                        radius: 1
                        color: scene.status.link ? "white" : "#88ffffff"
                    }
                }
                Label {
                    visible: !scene.status.link
                    text: "×"
                }
            }
            Row {
                visible: scene.cfg.show_battery && scene.status.battery !== undefined
                spacing: 8
                Rectangle {
                    y: 4
                    width: 25
                    height: 14
                    color: "transparent"
                    border.color: "white"
                    radius: 3
                    Rectangle {
                        x: 3
                        y: 3
                        width: 19 * (scene.status.battery || 0) / 100
                        height: 8
                        radius: 1
                        color: scene.status.charging ? "#83ffcc" : "white"
                    }
                    Rectangle {
                        x: 26
                        y: 5
                        width: 2
                        height: 4
                        color: "white"
                    }
                }
                Label {
                    text: (scene.status.battery || 0) + "%" + (scene.status.charging ? " +" : "")
                }
            }
        }
        Item {
            id: clock
            visible: scene.cfg.enabled && (scene.active || scene.cfg.show_secondary_clock)
            x: parent.width / 2
            y: parent.height / 2 - 115 - 40 * scene.shift
            scale: 1 - .14 * scene.shift
            readonly property bool twelve: scene.cfg.format === "12h"
            readonly property string format: (twelve ? "h" : "hh") + ":mm" + (scene.cfg.show_seconds ? ":ss" : "") + (twelve ? " AP" : "")
            Label {
                id: digits
                anchors.centerIn: parent
                width: content.width - 48
                height: 190
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                fontSizeMode: Text.Fit
                minimumPixelSize: 44
                font.pixelSize: 140
                font.weight: scene.cfg.font_weight === "Light" ? Font.Light : scene.cfg.font_weight === "Medium" ? Font.Medium : Font.Normal
                font.letterSpacing: -5
                text: Qt.formatTime(scene.ui.now, clock.format)
                onTextChanged: if (scene.motion && !scene.cfg.show_seconds)
                    minute.restart()
                NumberAnimation {
                    id: minute
                    target: digits
                    property: "opacity"
                    from: .65
                    to: 1
                    duration: 250
                }
            }
            Label {
                visible: scene.cfg.show_date
                anchors.horizontalCenter: parent.horizontalCenter
                y: 86
                font.pixelSize: 23
                font.letterSpacing: .4
                text: scene.ui.now.toLocaleDateString(Qt.locale(), "dddd, MMMM d")
            }
        }
        Panel {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: (scene.cfg.enabled ? 96 : 0) + 44 * (1 - scene.shift)
            opacity: scene.shift
            visible: opacity > 0
            sceneData: scene
        }
        Label {
            visible: scene.active && scene.cfg.show_unlock_hint
            anchors.horizontalCenter: parent.horizontalCenter
            y: parent.height - 82 - 12 * scene.shift
            font.pixelSize: 16
            opacity: 1 - scene.shift
            text: "Press any key to unlock"
        }
    }
}
