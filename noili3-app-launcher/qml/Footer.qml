pragma ComponentBehavior: Bound
import QtQuick

Item {
    id: footer
    required property var ui
    required property int count
    Rectangle {
        width: parent.width
        height: 1
        color: footer.ui.line
    }
    Row {
        anchors.verticalCenter: parent.verticalCenter
        visible: footer.ui.cfg.show_keyboard_hints
        spacing: 24 * footer.ui.unit
        Repeater {
            model: footer.width < 740 ? [["↵", "Launch"], ["Esc", "Close"]] : [["↑ ↓ ← →", "Navigate"], ["Enter", "Launch"], ["Ctrl + P", "Pin / unpin"], ["Esc", "Close"]]
            Row {
                id: hint
                required property var modelData
                spacing: 8
                Rectangle {
                    width: key.implicitWidth + 16
                    height: key.implicitHeight + 7
                    radius: 6
                    color: footer.ui.surface
                    border.color: footer.ui.line
                    Text {
                        id: key
                        anchors.centerIn: parent
                        text: hint.modelData[0]
                        color: footer.ui.foreground
                        font.pixelSize: Math.round(14 * footer.ui.unit)
                        font.family: footer.ui.cfg.font_family
                    }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: hint.modelData[1]
                    color: footer.ui.subtle
                    font.pixelSize: Math.round(15 * footer.ui.unit)
                    font.family: footer.ui.cfg.font_family
                }
            }
        }
    }
    Text {
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        text: footer.count + (footer.count === 1 ? " application" : " applications")
        font.pixelSize: Math.round(15 * footer.ui.unit)
        font.family: footer.ui.cfg.font_family
        color: footer.ui.subtle
    }
}
