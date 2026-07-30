import QtQuick

Item {
    id: root

    property color accent: "#2aabee"
    property color secondary: "#35c58a"
    property bool reducedMotion: false
    property int pulse: 0
    property real pointerX: width / 2
    property real pointerY: height / 2

    function burst() {
        pulse += 1
    }

    Canvas {
        id: canvas
        anchors.fill: parent
        opacity: 0.72

        property var motes: []
		property var ripples: []

        function initialize() {
            motes = []
            var count = root.reducedMotion ? 16 : 32
            for (var i = 0; i < count; ++i) {
                motes.push({
                    x: (i * 137 + 41) % Math.max(1, width),
                    y: (i * 83 + 29) % Math.max(1, height),
                    vx: ((i % 5) - 2) * 0.035,
                    vy: (((i * 3) % 5) - 2) * 0.026,
                    radius: i % 7 === 0 ? 1.9 : 1.05,
                    alpha: 0.14 + (i % 4) * 0.04
                })
            }
            requestPaint()
        }

        function emitBurst() {
            if (root.reducedMotion)
                return
			var next = ripples.slice(0)
			next.push({ x: root.pointerX, y: root.pointerY, radius: 8, life: 1 })
			ripples = next
        }

        function step() {
            var w = width
            var h = height
            for (var i = 0; i < motes.length; ++i) {
                var p = motes[i]
                var dx = p.x - root.pointerX
                var dy = p.y - root.pointerY
                var distance = Math.sqrt(dx * dx + dy * dy)
                if (distance < 140 && distance > 1) {
                    p.vx += dx / distance * 0.0035
                    p.vy += dy / distance * 0.0035
                }
                p.vx *= 0.994
                p.vy *= 0.994
                p.x += p.vx
                p.y += p.vy
                if (p.x < -8) p.x = w + 8
                if (p.x > w + 8) p.x = -8
                if (p.y < -8) p.y = h + 8
                if (p.y > h + 8) p.y = -8
            }
            var alive = []
            for (var j = 0; j < ripples.length; ++j) {
                var ripple = ripples[j]
				ripple.radius += 1.6
				ripple.life -= 0.025
                if (ripple.life > 0)
                    alive.push(ripple)
            }
			ripples = alive
            requestPaint()
        }

        onPaint: {
            var ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            for (var i = 0; i < motes.length; ++i) {
                var p = motes[i]
                ctx.globalAlpha = p.alpha
                ctx.fillStyle = root.accent
                ctx.beginPath()
                ctx.arc(p.x, p.y, p.radius, 0, Math.PI * 2)
                ctx.fill()
            }
			for (var a = 0; a < motes.length; ++a) {
				for (var b = a + 1; b < motes.length; ++b) {
					var dx = motes[a].x - motes[b].x
					var dy = motes[a].y - motes[b].y
					var distance = Math.sqrt(dx * dx + dy * dy)
					if (distance > 74) continue
					ctx.globalAlpha = (1 - distance / 74) * 0.055
					ctx.strokeStyle = root.accent
					ctx.beginPath()
					ctx.moveTo(motes[a].x, motes[a].y)
					ctx.lineTo(motes[b].x, motes[b].y)
					ctx.stroke()
				}
			}
            for (var j = 0; j < ripples.length; ++j) {
                var ripple = ripples[j]
				ctx.globalAlpha = Math.max(0, ripple.life * 0.16)
				ctx.strokeStyle = root.secondary
				ctx.lineWidth = 1
                ctx.beginPath()
				ctx.arc(ripple.x, ripple.y, ripple.radius, 0, Math.PI * 2)
				ctx.stroke()
            }
            ctx.globalAlpha = 1
        }

        onWidthChanged: initialize()
        onHeightChanged: initialize()
        Component.onCompleted: initialize()
        Connections {
            target: root
            function onPulseChanged() { canvas.emitBurst() }
        }
        Timer {
            interval: 16
            repeat: true
            running: root.visible && !root.reducedMotion
            onTriggered: canvas.step()
        }
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.NoButton
        hoverEnabled: true
        onPositionChanged: function(mouse) {
            root.pointerX = mouse.x
            root.pointerY = mouse.y
        }
        onExited: {
            root.pointerX = root.width / 2
            root.pointerY = root.height / 2
        }
    }
}
