import QtQuick

// Motion study only. All states are scripted.
Item {
    id: scene
    width: 1280
    height: 720
    property bool prism: Qt.application.arguments.indexOf("--prism") >= 0
    property real t: 0
    NumberAnimation on t {
        from: 0
        to: 6
        duration: 6000
        loops: Animation.Infinite
        running: Qt.application.arguments.indexOf("--play") >= 0
    }
    function ease(start, length) {
        let f = Math.max(0, Math.min(1, (t-start)/length))
        return f*f*(3-2*f)
    }
    readonly property real enter: ease(1.2, .65) - ease(5.2, .65)
    readonly property real success: ease(4, .36) - ease(5, .36)
    readonly property real axis: prism ? 278 : 640
    Image {
        anchors.fill: parent
        source: prism ? "prism.png" : "alpine.png"
        fillMode: Image.PreserveAspectCrop
    }
    Rectangle {
        anchors.fill: parent
        color: "#030e23"
        opacity: .09 + .21*enter
    }
    component Label: Text {
        font.family: "Noto Sans"
        font.pixelSize: 16
        color: "white"
    }
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0; color: "#99030b22" }
            GradientStop { position: .15; color: "transparent" }
        }
    }
    Row {
        x: 34
        y: 28
        spacing: 10
        Item {
            width: 18
            height: 21
            Rectangle {
                x: 4 + 6*success
                y: 1
                width: 10
                height: 15
                radius: 5
                color: "transparent"
                border.color: "white"
                border.width: 2
            }
            Rectangle { y: 9; width: 18; height: 12; radius: 3; color: "white" }
        }
        Label { text: success > .5 ? "Unlocked" : "Locked"; font.pixelSize: 15 }
    }
    Row {
        anchors.right: parent.right
        anchors.rightMargin: 34
        y: 28
        spacing: 16
        Label { text: "US"; font.pixelSize: 15 }
        Row {
            spacing: 2
            Repeater {
                model: 4
                Rectangle {
                    required property int index
                    width: 3
                    height: 5 + index*4
                    y: 19-height
                    radius: 1
                    color: "white"
                }
            }
        }
        Row {
            spacing: 8
            Rectangle {
                y: 4
                width: 25
                height: 14
                color: "transparent"
                border.color: "white"
                radius: 3
                Rectangle { x: 3; y: 3; width: 16; height: 8; radius: 1; color: "white" }
                Rectangle { x: 26; y: 5; width: 2; height: 4; color: "white" }
            }
            Label { text: "87%"; font.pixelSize: 15 }
        }
    }
    Item {
        x: axis
        y: (prism ? 318 : 245) - (prism ? 68 : 40)*enter
        scale: 1 - .14*enter
        Label {
            anchors.centerIn: parent
            text: "18:42"
            font.pixelSize: 140
            font.weight: Font.Light
            font.letterSpacing: -6
        }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 86
            text: "Friday, December 18"
            font.pixelSize: 23
            font.letterSpacing: .4
        }
    }
    Item {
        x: axis
        y: (prism ? 446 : 428) + 44*(1-enter)
        opacity: enter * (1-ease(4.92,.25))
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            y: -54
            font.pixelSize: 21
            font.weight: Font.Medium
            text: "Alex Morgan"
        }
        Rectangle {
            width: 354 - 298*success
            height: 56
            x: -width/2
            radius: (prism ? 28 : 14 + 14*success)
            color: success > .7 ? "#154b50" : "#cd0a162c"
            border.color: success > .7 ? "#81ffdf" : "#73baff"
            border.width: 2
            Label {
                x: 20
                anchors.verticalCenter: parent.verticalCenter
                color: "#cedbed"
                text: "Password"
                opacity: 1-ease(2.3,.12)
            }
            Row {
                x: 22
                y: 24
                spacing: 10
                opacity: 1-ease(3.9,.15)
                Repeater {
                    model: 8
                    Rectangle {
                        required property int index
                        width: 9
                        height: 9
                        radius: 5
                        color: "white"
                        scale: scene.ease(2.3+index*.14,.14)
                        opacity: scale
                    }
                }
            }
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                anchors.right: parent.right
                anchors.rightMargin: 8
                width: 40
                height: 40
                radius: prism ? 20 : 9
                color: "#2079dd"
                opacity: 1-success
                Label { anchors.centerIn: parent; text: "→"; font.pixelSize: 24 }
            }
            Label {
                anchors.centerIn: parent
                text: "✓"
                font.pixelSize: 28
                color: "#9fffe1"
                opacity: success
            }
        }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 70
            text: "Unlocked"
            opacity: success
        }
    }
    Label {
        x: axis-width/2
        y: (prism ? 478 : 638) - 12*enter
        text: "Press any key to unlock"
        opacity: 1-ease(1.15,.28)+ease(5.55,.4)
    }
}
