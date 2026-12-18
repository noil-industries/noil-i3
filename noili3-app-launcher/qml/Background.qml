pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects

Item {
    id: bg
    required property var ui
    Image {
        id: wallpaper
        anchors.fill: parent
        source: bg.ui.backend.generation && (bg.ui.backend.opened || bg.ui.progress > 0) ? "image://desktop/" + bg.ui.backend.generation : ""
        cache: false
        smooth: true
        visible: !effect.active
    }
    Loader {
        id: effect
        anchors.fill: parent
        active: !bg.ui.backend.software && bg.ui.cfg.background_blur && bg.ui.cfg.blur_radius > 0
        sourceComponent: Component {
            MultiEffect {
                layer.enabled: bg.ui.cfg.background_cache
                layer.textureSize: bg.ui.cfg.adaptive_quality ? Qt.size(Math.max(1, width / 3), Math.max(1, height / 3)) : Qt.size(width, height)
                layer.smooth: true
                source: wallpaper
                blurEnabled: true
                blurMax: bg.ui.cfg.blur_radius
                blur: bg.ui.progress
                autoPaddingEnabled: false
            }
        }
    }
    Rectangle {
        anchors.fill: parent
        opacity: bg.ui.progress * bg.ui.cfg.background_opacity
        gradient: Gradient {
            GradientStop {
                position: 0
                color: bg.ui.light ? "#eef6ff" : "#101927"
            }
            GradientStop {
                position: 0.65
                color: bg.ui.light ? "#eef3fc" : "#080f1c"
            }
            GradientStop {
                position: 1
                color: bg.ui.light ? "#dbe7f9" : "#070d16"
            }
        }
    }
}
