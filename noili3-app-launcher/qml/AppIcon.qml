pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Item {
    id: cell
    required property var ui
    required property bool pinned
    required property int index
    required property int appId
    required property string label
    required property string iconKey
    readonly property bool chosen: ui.inPins === pinned && ui.selected === appId
    readonly property real delay: Math.min(0.36, (index % ui.columns + (pinned ? 0 : 2)) * ui.cfg.stagger_delay / Math.max(1, ui.cfg.opening_duration))
    readonly property real reveal: Math.max(0, (ui.progress - delay) / (1 - delay))
    Accessible.name: label
    Accessible.role: Accessible.Button
    Accessible.focused: chosen
    Accessible.onPressAction: ui.run(appId)
    z: pointer.drag.active ? 10 : 0

    Item {
        id: body
        width: parent.width
        height: parent.height
        opacity: cell.reveal
        y: (1 - cell.reveal) * 18
        scale: pointer.pressed || (cell.chosen && cell.ui.busy) ? 0.92 : cell.chosen ? 1.06 : 1
        Behavior on scale {
            NumberAnimation {
                duration: cell.ui.speed(cell.ui.cfg.hover_duration)
                easing.type: Easing.OutCubic
            }
        }
        Image {
            id: icon
            anchors.horizontalCenter: parent.horizontalCenter
            y: (parent.height - height - (cell.ui.cfg.show_labels ? cell.ui.textSize + 14 : 0)) / 2
            width: Math.min(cell.ui.iconSize, Math.max(20, cell.height - (cell.ui.cfg.show_labels ? cell.ui.textSize + 30 : 16)))
            height: width
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            cache: cell.ui.cfg.icon_cache
            sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)
            source: "image://icons/i" + encodeURIComponent(cell.iconKey)
            smooth: true
        }
        Text {
            id: caption
            anchors.horizontalCenter: parent.horizontalCenter
            y: icon.y + icon.height + 9 * cell.ui.unit
            visible: cell.ui.cfg.show_labels
            width: parent.width - 20
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignHCenter
            text: cell.label
            textFormat: Text.PlainText
            font.family: cell.ui.cfg.font_family
            font.pixelSize: cell.ui.textSize
            color: cell.ui.foreground
            opacity: cell.reveal
        }
    }
    MouseArea {
        id: pointer
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        drag.target: cell.pinned ? body : null
        drag.axis: Drag.XAxis
        preventStealing: cell.pinned
        onPositionChanged: mouse => {
            if (!drag.active && !cell.ui.menuOpen)
                cell.ui.hover(cell.pinned, cell.index, mapToItem(cell.ui, mouse.x, mouse.y));
        }
        onReleased: mouse => {
            if (drag.active) {
                cell.ui.movePin(cell.index, mouse.x);
                body.x = 0;
            }
        }
        onCanceled: body.x = 0
        onClicked: mouse => {
            cell.ui.choose(cell.pinned, cell.index);
            if (mouse.button === Qt.RightButton)
                cell.ui.context(cell.appId, mapToItem(cell.ui, mouse.x, mouse.y));
            else
                cell.ui.run(cell.appId);
        }
        ToolTip.visible: containsMouse && cell.chosen && (caption.truncated || !caption.visible) && !cell.ui.menuOpen
        ToolTip.delay: 550
        ToolTip.text: cell.label
    }
}
