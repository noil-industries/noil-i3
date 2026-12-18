pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic

Item {
    id: root
    required property var backend
    readonly property var cfg: backend.config
    readonly property bool light: cfg.theme === "light"
    readonly property color foreground: light ? "#142136" : "#f7faff"
    readonly property color subtle: light ? "#334962" : "#cad5e6"
    readonly property color line: light ? "#35445070" : "#40c9dbff"
    readonly property color surface: light ? "#60ffffff" : "#47101d30"
    readonly property color accent: cfg.accent_color
    readonly property bool motion: cfg.enabled && !cfg.reduced_motion
    readonly property real unit: Math.max(0.74, Math.min(2.1, width / 1750, height / 960))
    readonly property int textSize: Math.max(13, Math.round(17 * unit))
    readonly property int margin: Math.min(width / 6, Math.round(cfg.horizontal_margin * unit))
    readonly property int columns: Math.max(1, Math.min(Math.floor(panel.width / 92), cfg.columns || Math.floor(panel.width / ((110 + cfg.spacing * 2) * unit))))
    readonly property int stride: Math.floor(panel.width / columns)
    readonly property int iconSize: Math.min(stride - 34, Math.round(Math.min(cfg.icon_size, 100) * unit))
    readonly property int rowHeight: Math.round(iconSize + (cfg.spacing + (cfg.show_labels ? 30 : 8)) * unit)
    readonly property bool showPins: cfg.show_favorites && pins.count > 0 && !search.text.trim() && height > rowHeight * 2 + 220 * unit
    readonly property bool menuOpen: menu.opened
    property bool inPins: false
    property bool moved: false
    property bool busy: false
    property int selected: -1
    property bool contextPinned: false
    property int contextId: -1
    property point lastPointer: Qt.point(-1, -1)
    property real progress: 0
    property bool loaded: false
    function speed(ms) {
        return motion ? ms : 0;
    }
    function choose(fav, i, scroll = true) {
        const view = fav ? pins : grid;
        const index = Math.min(Math.max(0, i), view.count - 1);
        inPins = fav;
        view.currentIndex = index;
        selected = view.model.at(index);
        if (scroll && index >= 0)
            view.positionViewAtIndex(index, GridView.Contain);
    }
    function hover(fav, i, pos) {
        if (progress < 1)
            return;
        if (pos.x === lastPointer.x && pos.y === lastPointer.y)
            return;
        lastPointer = pos;
        moved = true;
        choose(fav, i, false);
    }
    function context(id, pos) {
        contextPinned = backend.favorites.locate(id) >= 0;
        contextId = id;
        menu.popup(pos.x, pos.y);
    }
    function togglePin(id) {
        if (id < 0)
            return;
        const old = pins.currentIndex;
        contextId = -1;
        backend.pin(id, -1);
        if (inPins)
            choose(showPins, showPins ? old : grid.model.locate(id));
    }
    function movePin(i, x) {
        const to = Math.max(0, Math.min(pins.count - 1, i + Math.floor(x / stride)));
        if (i !== to)
            backend.pin(pins.model.at(i), pins.model.at(to));
        choose(true, to);
    }
    function run(id) {
        if (id < 0 || busy)
            return;
        busy = true;
        backend.launch(id);
    }
    function filter() {
        let keep = selected;
        backend.filter(search.text);
        const pos = grid.model.locate(keep);
        if (pos < 0 || !search.text.trim())
            moved = false;
        choose(false, moved ? pos : 0);
    }
    function key(e) {
        const k = e.key;
        const ctrl = e.modifiers & Qt.ControlModifier;
        const index = inPins ? pins.currentIndex : grid.currentIndex;
        if ([Qt.Key_PageUp, Qt.Key_PageDown, Qt.Key_Home, Qt.Key_End, Qt.Key_Left, Qt.Key_Right, Qt.Key_Up, Qt.Key_Down].includes(k))
            moved = true;
        e.accepted = true;
        if (k === Qt.Key_D && (e.modifiers & Qt.AltModifier)) {
            if (!e.isAutoRepeat)
                backend.command("toggle");
        } else if (k === Qt.Key_Escape) {
            if (search.text)
                search.clear();
            else
                backend.command("hide");
        } else if (ctrl && k === Qt.Key_F) {
            search.forceActiveFocus();
            search.selectAll();
        } else if (ctrl && k === Qt.Key_P)
            togglePin(selected);
        else if (k === Qt.Key_Return || k === Qt.Key_Enter)
            run(selected);
        else if (k === Qt.Key_Tab || k === Qt.Key_Backtab)
            choose(showPins && !inPins, 0);
        else if (k === Qt.Key_Home)
            choose(inPins, 0);
        else if (k === Qt.Key_End)
            choose(inPins, (inPins ? pins : grid).count - 1);
        else if (k === Qt.Key_Right || k === Qt.Key_Left)
            choose(inPins, index + (k === Qt.Key_Right ? 1 : -1));
        else if (k === Qt.Key_Down)
            choose(false, inPins ? index % columns : index + columns);
        else if (k === Qt.Key_Up) {
            if (!inPins && index < columns && showPins)
                choose(true, index);
            else if (!inPins)
                choose(false, index - columns);
        } else if (k === Qt.Key_PageDown || k === Qt.Key_PageUp)
            choose(false, index + (k === Qt.Key_PageDown ? 1 : -1) * columns * Math.max(1, Math.floor(grid.height / grid.cellHeight)));
        else
            e.accepted = false;
    }

    NumberAnimation {
        id: transition
        target: root
        property: "progress"
        easing.type: Easing.OutCubic
        onFinished: if (!root.backend.opened)
            root.backend.dismissed()
    }
    Connections {
        target: root.backend
        function onReady() {
            root.loaded = true;
            root.choose(false, 0);
        }
        function onPrepare() {
            root.busy = false;
            root.moved = false;
            root.lastPointer = root.backend.pointer();
            menu.close();
            search.clear();
            root.filter();
            root.choose(false, 0);
            grid.positionViewAtBeginning();
            pins.positionViewAtBeginning();
            search.forceActiveFocus();
        }
        function onChanged() {
            transition.stop();
            const opening = root.backend.opened;
            transition.to = opening ? 1 : 0;
            transition.duration = root.speed((opening ? root.cfg.opening_duration : root.cfg.closing_duration) * Math.abs(transition.to - root.progress));
            transition.restart();
        }
        function onFailed(message) {
            root.busy = false;
            errorMessage.text = message;
            errorTimer.restart();
        }
    }
    Background {
        anchors.fill: parent
        ui: root
    }
    Item {
        id: panel
        x: root.margin
        width: root.width - 2 * x
        height: root.height
        opacity: root.progress
        scale: 0.97 + 0.03 * root.progress
        Rectangle {
            id: field
            y: Math.round((46 - 12 * (1 - root.progress)) * root.unit)
            width: Math.min(parent.width, 780 * root.unit)
            height: Math.round(70 * root.unit)
            anchors.horizontalCenter: parent.horizontalCenter
            radius: Math.min(height / 2, root.cfg.corner_radius * root.unit)
            color: root.light ? "#bcffffff" : "#ad101a29"
            readonly property bool editing: root.backend.opened && !root.menuOpen
            border.width: editing ? 2 : 1
            border.color: editing ? Qt.alpha(root.accent, 0.8) : root.line
            Behavior on border.color {
                ColorAnimation {
                    duration: root.speed(120)
                }
            }
            Rectangle {
                anchors.fill: parent
                anchors.margins: -3
                radius: field.radius + 3
                color: "transparent"
                border.width: 3
                border.color: Qt.alpha(root.accent, 0.12)
                visible: field.editing
            }
            Rectangle {
                x: 25 * root.unit
                y: parent.height / 2 - height / 2 - 2
                width: 21 * root.unit
                height: width
                radius: width / 2
                border.color: root.subtle
                border.width: 2
                color: "transparent"
                Rectangle {
                    x: parent.width - 5
                    y: parent.height
                    rotation: 45
                    width: 10 * root.unit
                    height: 2
                    color: root.subtle
                }
            }
            TextField {
                id: search
                objectName: "searchField"
                anchors.fill: parent
                leftPadding: 68 * root.unit
                rightPadding: 58 * root.unit
                focus: true
                cursorDelegate: Rectangle {
                    width: 2
                    color: root.accent
                }
                color: root.foreground
                selectionColor: root.accent
                placeholderText: "Search applications…"
                Accessible.name: "Search applications"
                placeholderTextColor: root.subtle
                font.family: root.cfg.font_family
                font.pixelSize: 23 * root.unit
                background: null
                Keys.onPressed: event => root.key(event)
                onTextChanged: if (root.loaded)
                    root.filter()
            }
            ToolButton {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: parent.height
                visible: search.text.length > 0
                background: null
                focusPolicy: Qt.NoFocus
                Accessible.name: "Clear search"
                contentItem: Text {
                    text: "×"
                    color: root.foreground
                    font.pixelSize: 28 * root.unit
                    horizontalAlignment: Text.AlignHCenter
                }
                onClicked: search.clear()
            }
        }
        Heading {
            id: favoriteTitle
            y: 144 * root.unit
            visible: root.showPins
            opacity: Math.max(0, Math.min(1, (title.y - pins.y - pins.height) / (33 * root.unit)))
            text: "Favorites"
        }
        ListView {
            id: pins
            visible: root.showPins
            opacity: Math.max(0, Math.min(1, (title.y - pins.y - pins.height) / (33 * root.unit)))
            y: favoriteTitle.y + favoriteTitle.height + 12 * root.unit
            width: root.stride * root.columns
            height: root.rowHeight
            orientation: ListView.Horizontal
            model: root.backend.favorites
            WheelHandler {
                onWheel: event => {
                    const delta = event.pixelDelta.y || event.angleDelta.y;
                    pins.contentX = Math.max(0, Math.min(pins.contentWidth - pins.width, pins.contentX - delta));
                    event.accepted = true;
                }
            }
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            delegate: AppIcon {
                ui: root
                pinned: true
                width: root.stride
                height: root.rowHeight
            }
            add: Transition {
                NumberAnimation {
                    property: "opacity"
                    from: 0
                    to: 1
                    duration: root.speed(170)
                }
            }
            remove: Transition {
                NumberAnimation {
                    property: "opacity"
                    to: 0
                    duration: root.speed(110)
                }
            }
            displaced: Transition {
                NumberAnimation {
                    properties: "x,y"
                    duration: root.speed(160)
                    easing.type: Easing.OutCubic
                }
            }
            move: Transition {
                NumberAnimation {
                    properties: "x,y"
                    duration: root.speed(180)
                    easing.type: Easing.OutCubic
                }
            }
        }
        Rectangle {
            visible: root.showPins
            opacity: Math.max(0, Math.min(1, (title.y - pins.y - pins.height) / (33 * root.unit)))
            y: pins.y + pins.height + 13 * root.unit
            width: parent.width
            height: 1
            color: root.line
        }
        Heading {
            id: title
            y: root.showPins ? pins.y + pins.height + 33 * root.unit : favoriteTitle.y
            text: search.text.trim() ? "Search results" : "All applications"
            Behavior on y {
                NumberAnimation {
                    duration: root.speed(160)
                    easing.type: Easing.OutCubic
                }
            }
        }
        GridView {
            id: grid
            y: title.y + title.height + 13 * root.unit
            width: root.columns * root.stride
            readonly property real room: Math.max(1, hintBar.y - y - 10 * root.unit)
            readonly property int rows: Math.max(1, Math.round(room / root.rowHeight))
            height: room
            cellWidth: root.stride
            cellHeight: Math.floor(room / rows)
            model: root.backend.apps
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            flickDeceleration: 1800
            maximumFlickVelocity: 3500
            cacheBuffer: cellHeight
            reuseItems: false
            delegate: AppIcon {
                ui: root
                pinned: false
                width: root.stride
                height: grid.cellHeight
            }
            ScrollBar.vertical: ScrollBar {
                policy: ScrollBar.AsNeeded
                width: 8
                palette.mid: root.subtle
            }
            add: Transition {
                NumberAnimation {
                    property: "opacity"
                    from: 0
                    to: 1
                    duration: root.speed(125)
                }
            }
            remove: Transition {
                NumberAnimation {
                    property: "opacity"
                    to: 0
                    duration: root.speed(85)
                }
            }
            displaced: Transition {
                NumberAnimation {
                    properties: "x,y"
                    duration: root.speed(150)
                    easing.type: Easing.OutCubic
                }
            }
            move: Transition {
                NumberAnimation {
                    properties: "x,y"
                    duration: root.speed(150)
                    easing.type: Easing.OutCubic
                }
            }
        }
        Item {
            id: marker
            z: -1
            readonly property var view: root.inPins ? pins : grid
            readonly property int idx: Math.max(0, view.currentIndex)
            readonly property real offsetX: root.inPins ? pins.contentX : 0
            readonly property real offsetY: root.inPins ? 0 : grid.contentY - grid.originY
            anchors.fill: parent
            visible: root.selected >= 0
            Rectangle {
                id: highlight
                property real targetX: (root.inPins ? marker.idx : marker.idx % root.columns) * root.stride
                property real targetY: marker.view.y + (root.inPins ? 0 : Math.floor(marker.idx / root.columns) * grid.cellHeight)
                x: targetX - marker.offsetX + (root.stride - width) / 2
                y: targetY - marker.offsetY + 4
                visible: y >= marker.view.y && y + height <= marker.view.y + marker.view.height + 1 && x >= 0 && x + width <= marker.width
                width: Math.min(root.stride - 8, root.rowHeight + 18)
                height: (root.inPins ? root.rowHeight : grid.cellHeight) - 8
                radius: root.cfg.corner_radius * root.unit
                color: Qt.alpha(root.accent, root.light ? 0.19 : 0.21)
                border.width: 2
                border.color: root.accent
                Behavior on targetX {
                    NumberAnimation {
                        duration: root.speed(root.cfg.selection_duration)
                        easing.type: root.cfg.spring_selection ? Easing.OutBack : Easing.OutCubic
                        easing.overshoot: 0.45
                    }
                }
                Behavior on targetY {
                    NumberAnimation {
                        duration: root.speed(root.cfg.selection_duration)
                        easing.type: root.cfg.spring_selection ? Easing.OutBack : Easing.OutCubic
                        easing.overshoot: 0.45
                    }
                }
            }
        }
        Text {
            anchors.centerIn: grid
            opacity: grid.count === 0 ? 1 : 0
            text: root.loaded ? "No matching applications" : "Loading applications…"
            color: root.subtle
            font.pixelSize: 22 * root.unit
            Behavior on opacity {
                NumberAnimation {
                    duration: root.speed(120)
                }
            }
        }
        Footer {
            id: hintBar
            ui: root
            count: grid.count
            width: parent.width
            height: 77 * root.unit
            anchors.bottom: parent.bottom
            opacity: root.progress
        }
    }

    component Heading: Text {
        color: root.foreground
        font.family: root.cfg.font_family
        font.pixelSize: Math.round(24 * root.unit)
        font.weight: Font.DemiBold
        leftPadding: 6
    }
    component ActionItem: MenuItem {
        id: action
        implicitHeight: 44 * root.unit
        contentItem: Text {
            text: action.text
            color: "#f1f6ff"
            verticalAlignment: Text.AlignVCenter
            font.family: root.cfg.font_family
            font.pixelSize: root.textSize
            leftPadding: 8
        }
        background: Rectangle {
            color: action.highlighted || action.hovered ? "#275d95" : "transparent"
            radius: 7
        }
    }
    Menu {
        id: menu
        width: 240 * root.unit
        padding: 6
        background: Rectangle {
            radius: 12
            color: "#152333"
            border.color: "#61748c"
        }
        palette.text: "white"
        palette.windowText: "white"
        palette.highlight: root.accent
        ActionItem {
            text: "Launch"
            onTriggered: root.run(root.contextId)
        }
        ActionItem {
            text: root.contextPinned ? "Unpin from favorites" : "Pin to favorites"
            onTriggered: root.togglePin(root.contextId)
        }
        onClosed: search.forceActiveFocus()
    }
    Text {
        id: errorMessage
        anchors.horizontalCenter: parent.horizontalCenter
        y: field.y + field.height + 6
        visible: errorTimer.running
        textFormat: Text.PlainText
        color: "#ffada5"
    }
    Timer {
        id: errorTimer
        interval: 3500
    }
}
