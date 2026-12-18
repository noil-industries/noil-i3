# NOIL i3 lock screen studies

These six-second Qt Quick animations simulate typing and a successful unlock. They accept no input and cannot secure a session. The name, clock and system indicators are sample data.

| Design | Motion | Idle | Password entry |
| --- | --- | --- | --- |
| Alpine | [GIF](alpine.gif) | [PNG](alpine-idle.png) | [PNG](alpine-entry.png) |
| Prism | [GIF](prism.gif) | [PNG](prism-idle.png) | [PNG](prism-entry.png) |

Run the preview from this directory with Qt 6.

```sh
qml6 Concept.qml -- --play
qml6 Concept.qml -- --play --prism
```

The QML draws the interface over the AI-generated backgrounds in `alpine.png` and `prism.png`. Both layouts use a 1280 × 720 canvas. The GIFs run at 25 fps.
