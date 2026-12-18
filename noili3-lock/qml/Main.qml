pragma ComponentBehavior: Bound
import QtQuick

Rectangle {
    id: root
    required property var cfg
    required property bool preview
    required property bool software
    required property var systemStatus
    property var screenInfo: ({
            outputs: [],
            active: 0
        })
    property var keyboard: ({})
    property int dots: 0
    property string phase: "LockedIdle"
    property date now: new Date()
    color: "#061124"
    Timer {
        interval: root.cfg.show_seconds ? 1000 : Math.max(100, 60000 - root.now.getSeconds() * 1000 - root.now.getMilliseconds())
        running: root.cfg.enabled
        repeat: true
        onTriggered: root.now = new Date()
    }
    Repeater {
        model: root.preview ? 1 : root.screenInfo.outputs
        delegate: Alpine {
            required property int index
            required property var modelData
            readonly property var output: root.preview ? {
                x: 0,
                y: 0,
                w: root.width,
                h: root.height,
                name: ""
            } : modelData
            x: output.x
            y: output.y
            width: output.w
            height: output.h
            active: index === root.screenInfo.active
            sourceImage: root.cfg.wallpapers[output.name] || root.cfg.wallpaper
            ui: root
        }
    }
    // A preview has no input handlers or connection to the guard.
    Timer {
        property int frame: 0
        running: root.preview
        repeat: true
        interval: 100
        onTriggered: {
            frame = (frame + 1) % 100;
            if (frame === 15 || frame === 58)
                root.phase = "PasswordEntry";
            if ((frame >= 25 && frame < 33) || (frame >= 60 && frame < 68))
                root.dots++;
            if (frame === 34 || frame === 69) {
                root.phase = "Authenticating";
                root.dots = 0;
            }
            if (frame === 43)
                root.phase = "AuthenticationFailed";
            if (frame === 78)
                root.phase = "AuthenticationSucceeded";
            if (frame === 86)
                root.phase = "Unlocking";
            if (frame === 94)
                root.phase = "LockedIdle";
        }
    }
    Rectangle {
        visible: root.preview
        anchors.horizontalCenter: parent.horizontalCenter
        y: 12
        color: "#e10c1831"
        radius: 10
        width: badge.width + 24
        height: 28
        Text {
            id: badge
            anchors.centerIn: parent
            text: "PREVIEW  •  NO INPUT"
            color: "#bedbff"
            font.pixelSize: 12
            font.letterSpacing: 1
        }
    }
}
