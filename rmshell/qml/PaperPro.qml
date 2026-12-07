import QtQuick

Rectangle {
    id: screen
    width: 1620
    height: 2160
    color: "white"
    readonly property bool launcherReady: launcher.status === Loader.Ready

    // The apps share a fixed Move layout. Keep its aspect ratio and fit it
    // inside the larger Paper Pro screen, including the full-page apps.
    Loader {
        id: launcher
        width: 954
        height: 1696
        anchors.centerIn: parent
        scale: Math.min(screen.width / width, screen.height / height)
        clip: true
        focus: true
        source: launcherUrl
    }
}
