import QtQuick
import QtQuick.Controls
import QtQuick.Effects

Slider {
    id: control
    signal valueChangedByUser(real value)
    implicitWidth: 32
    implicitHeight: 150
    orientation: Qt.Vertical
    from: 0.0
    to: 1.0
    value: 0.5
    stepSize: 0.0
    snapMode: Slider.NoSnap

    property color borderColor: palette.dark

    // Optional background item behind this slider for real frosted backdrop blur
    property Item backdropSource: null
    property real blurAmount: 0.75

    // "" for the built-in animated sun.
    property url iconSource: ""
    property int iconSize: 28
    property int iconBottomMargin: 10

    property bool pointerActive: false

    property color lightColor: "#e3e3e3"
    property color darkColor:  "#1C1C1E"

    // Top of the slider (y = 0) represents the maximum value.
    // Bottom of the slider (y = height) represents the minimum value.
    function updateFromY(posY) {
        const clampedY = Math.max(0, Math.min(height, posY))
        const ratio = 1.0 - (clampedY / height)
        const newValue = control.from + ratio * (control.to - control.from)
        control.valueChangedByUser(newValue)
    }

    handle: Item {
        width: control.width
        height: control.height
        opacity: 0
    }

    MouseArea {
        id: pointerArea
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton
        preventStealing: control.pointerActive

        onPressed: function(mouse) {
            control.pointerActive = true
            control.updateFromY(mouse.y)
        }

        onPositionChanged: function(mouse) {
            if (control.pointerActive) {
                control.updateFromY(mouse.y)
            }
        }

        onReleased: {
            control.pointerActive = false
        }

        onCanceled: {
            control.pointerActive = false
        }
    }

    background: Item {
        id: bgContainer
        anchors.fill: parent

        // Keep sourceRect synced to where this slider sits inside `backdropSource`
        property point mappedTopLeft: (control.backdropSource && bgContainer.parent)
            ? bgContainer.mapToItem(control.backdropSource, 0, 0)
            : Qt.point(0, 0)

        // Shared rounded-rectangle mask matching full track size
        Item {
            id: trackMask
            anchors.fill: parent
            visible: false
            layer.enabled: true
            layer.smooth: true

            Rectangle {
                anchors.fill: parent
                radius: width * 0.28
                color: "#FFFFFF"
            }
        }

        // 1. Live blurred backdrop sampled from `backdropSource` and clipped to pill shape
        ShaderEffectSource {
            id: backdropGrab
            anchors.fill: parent
            visible: false
            live: true
            recursive: false
            sourceItem: control.backdropSource
            sourceRect: Qt.rect(
                bgContainer.mappedTopLeft.x,
                bgContainer.mappedTopLeft.y,
                width,
                height
            )
        }

        MultiEffect {
            id: blurredBackdrop
            anchors.fill: parent
            visible: control.backdropSource !== null
            source: backdropGrab
            blurEnabled: true
            blur: control.blurAmount
            blurMax: 64
            maskEnabled: true
            maskSource: trackMask
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }

        // 2. Translucent dark tint over the blur (or standalone pill when no backdropSource is set)
        Rectangle {
            id: trackTint
            anchors.fill: parent
            radius: width * 0.28
            color: control.backdropSource ? colorWithAlpha(palette.mid, 0.5) : palette.mid

            border.color: borderColor
            border.width: 1
        }

        // 3. Active white fill + dynamic icon clipped to the rounded pill
        Item {
            id: maskedContent
            anchors.fill: parent
            visible: false
            layer.enabled: true

            Rectangle {
                id: fillRect
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: ((control.value - control.from) / (control.to - control.from)) * parent.height
                color: control.lightColor
            }

            // Reactive top edge of the fill and vertical center of the icon
            property real fillTopY: parent.height - fillRect.height
            property real iconCenterY: parent.height - control.iconBottomMargin - (control.iconSize / 2)
            property color iconColor: fillTopY < iconCenterY ? control.darkColor : control.lightColor

            Item {
                id: iconHost
                width: control.iconSize
                height: control.iconSize
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: control.iconBottomMargin

                Image {
                    id: customImageSource
                    anchors.fill: parent
                    source: control.iconSource
                    sourceSize: Qt.size(control.iconSize * 2, control.iconSize * 2)
                    fillMode: Image.PreserveAspectFit
                    mipmap: true
                    visible: false
                    layer.enabled: control.iconSource.toString().length > 0
                }

                MultiEffect {
                    anchors.fill: parent
                    visible: control.iconSource.toString().length > 0
                    source: customImageSource
                    brightness: 1.0
                    colorization: 1.0
                    colorizationColor: maskedContent.iconColor
                }

                Canvas {
                    id: sunIcon
                    anchors.fill: parent
                    visible: control.iconSource.toString().length === 0

                    property color activeColor: maskedContent.iconColor
                    property real sliderVal: control.visualPosition

                    onActiveColorChanged: {
                        if (available) {
                            requestPaint();
                        }
                    }
                    onSliderValChanged: {
                        if (available) {
                            requestPaint();
                        }
                    }
                    onVisibleChanged: {
                        if (visible && available) {
                            requestPaint();
                        }
                    }

                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.clearRect(0, 0, width, height)

                        const cx = width / 2
                        const cy = height / 2
                        const coreRadius = 5.2
                        const innerRayRadius = 7.5
                        const outerRayRadius = 9.5 + (control.visualPosition * 2.5)

                        ctx.fillStyle = activeColor
                        ctx.strokeStyle = activeColor
                        ctx.lineWidth = 2.0
                        ctx.lineCap = "round"

                        ctx.beginPath();
                        ctx.arc(cx, cy, coreRadius, 0, Math.PI * 2)
                        ctx.fill();

                        for (let i = 0; i < 8; i++) {
                            const angle = (i * Math.PI) / 4;
                            const x1 = cx + Math.cos(angle) * innerRayRadius
                            const y1 = cy + Math.sin(angle) * innerRayRadius
                            const x2 = cx + Math.cos(angle) * outerRayRadius
                            const y2 = cy + Math.sin(angle) * outerRayRadius

                            ctx.beginPath()
                            ctx.moveTo(x1, y1)
                            ctx.lineTo(x2, y2)
                            ctx.stroke()
                        }
                    }
                }
            }
        }

        MultiEffect {
            anchors.fill: parent
            source: maskedContent
            maskEnabled: true
            maskSource: trackMask
            maskThresholdMin: 0.5
            maskSpreadAtMin: 1.0
        }
    }

    scale: (control.pressed || control.pointerActive) ? 1.03 : 1.0
    Behavior on scale {
        NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
    }

    function colorWithAlpha(color, alpha) {
        return Qt.hsla(color.hslHue, color.hslSaturation, color.hslLightness, alpha)
    }
}
