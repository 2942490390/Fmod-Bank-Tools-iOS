import QtQuick

// 标签栏图标：使用 Canvas 绘制的线性图标。
Canvas {
    id: canvas

    property string kind: "extract"
    property color color: Theme.inkSoft

    onKindChanged: requestPaint()
    onColorChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    Component.onCompleted: requestPaint()

    onPaint: {
        var ctx = getContext("2d");
        ctx.clearRect(0, 0, width, height);
        var s = Math.min(width, height) / 24.0;
        ctx.save();
        ctx.translate((width - 24 * s) / 2, (height - 24 * s) / 2);
        ctx.scale(s, s);
        ctx.strokeStyle = canvas.color;
        ctx.fillStyle = canvas.color;
        ctx.lineWidth = 1.9;
        ctx.lineCap = "round";
        ctx.lineJoin = "round";

        if (kind === "extract") {
            ctx.beginPath();
            ctx.moveTo(12, 4);
            ctx.lineTo(12, 14);
            ctx.moveTo(7.2, 9.6);
            ctx.lineTo(12, 14.4);
            ctx.lineTo(16.8, 9.6);
            ctx.moveTo(4.5, 15.5);
            ctx.lineTo(4.5, 19.5);
            ctx.lineTo(19.5, 19.5);
            ctx.lineTo(19.5, 15.5);
            ctx.stroke();
        } else if (kind === "rebuild") {
            ctx.beginPath();
            ctx.arc(12, 12, 6.8, -Math.PI * 0.80, Math.PI * 0.62);
            ctx.stroke();
            var ex = 12 + 6.8 * Math.cos(Math.PI * 0.62);
            var ey = 12 + 6.8 * Math.sin(Math.PI * 0.62);
            ctx.beginPath();
            ctx.moveTo(ex - 4.2, ey - 0.4);
            ctx.lineTo(ex + 0.4, ey + 0.6);
            ctx.lineTo(ex - 1.3, ey - 4.0);
            ctx.stroke();
        } else if (kind === "password") {
            ctx.beginPath();
            ctx.arc(8, 12, 4.0, 0, Math.PI * 2);
            ctx.stroke();
            ctx.beginPath();
            ctx.moveTo(12, 12);
            ctx.lineTo(21, 12);
            ctx.moveTo(17.2, 12);
            ctx.lineTo(17.2, 15.8);
            ctx.moveTo(20.2, 12);
            ctx.lineTo(20.2, 14.8);
            ctx.stroke();
        } else {
            ctx.beginPath();
            ctx.arc(12, 12, 8.2, 0, Math.PI * 2);
            ctx.stroke();
            ctx.beginPath();
            ctx.arc(12, 8.2, 1.1, 0, Math.PI * 2);
            ctx.fill();
            ctx.beginPath();
            ctx.moveTo(12, 11.2);
            ctx.lineTo(12, 16.2);
            ctx.stroke();
        }
        ctx.restore();
    }
}
