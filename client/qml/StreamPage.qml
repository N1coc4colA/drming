import QtQuick
import QtQuick.Controls
import VideoStream

// Full-screen playback view. The header is revealed temporarily on pointer
// activity so the video remains unobstructed during normal use.
EasyPage {
    id: root

    signal back
    overlayHeaderBar: true

    property bool headerPointerInArea: false
    property bool controlsVisible: true
    property var bmanager: brightnessManager()

    headerBarVisible: root.controlsVisible

    function showControls() {
        root.controlsVisible = true
        hideControlsTimer.restart()
    }

    Timer {
        id: hideControlsTimer
        interval: 3000
        repeat: false

        onTriggered: {
            if (!root.headerPointerInArea) {
                root.controlsVisible = false
            } else {
                hideControlsTimer.restart()
            }
        }
    }

    headerBar.leftContent: EasyButton {
        display: AbstractButton.IconOnly
        icon.source: "qrc:/assets/go-previous.svg"

        height: headerBar.centerHeight
        width: headerBar.centerHeight

        onClicked: root.back()
    }

    overlay: Item {
        anchors.fill: parent

        MouseArea {
            id: headerHotZone
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: root.headerBar.implicitHeight

            hoverEnabled: true
            // Always accept clicks; let the handler decide what to do
            acceptedButtons: Qt.AllButtons

            onClicked: {
                if (!root.controlsVisible) {
                    root.controlsVisible = true
                }
                root.showControls()
            }
            onEntered: {
                root.headerPointerInArea = true
                if (!root.controlsVisible) {
                    root.controlsVisible = true
                }
                root.showControls()
            }
            onExited: {
                root.headerPointerInArea = false
                root.showControls()
            }
        }
    }

    content: VideoFrame {
        id: stream

        Component.onCompleted: {
            networkLink().setItem(stream)
        }
    }

    onVisibleChanged: {
        if (root.visible) {
            root.controlsVisible = true
            hideControlsTimer.restart()
        } else {
            hideControlsTimer.stop()
            root.headerPointerInArea = false
            root.controlsVisible = true
        }
    }

    SideSlider {
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.rightMargin: 10

        backdropSource: root

        value: root.bmanager.brightness

        visible: root.controlsVisible && root.bmanager.available
        onValueChangedByUser: function(newValue) {
            root.bmanager.brightness = newValue
        }
    }
}
