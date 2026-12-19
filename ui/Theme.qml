pragma Singleton
import QtQuick

// 界面颜色、圆角与尺寸令牌，包含浅色与深色两套配色。
// dark 属性由 Main.qml 根据系统外观写入。
QtObject {
    property bool dark: false

    // 背景与表面
    readonly property color bg: dark ? "#0B0F17" : "#F3F6FB"
    readonly property color surface: dark ? "#171C26" : "#FFFFFF"
    readonly property color surfaceSecondary: dark ? "#232A37" : "#E9EEF6"
    readonly property color surfacePressed: dark ? "#2C3444" : "#DCE4F0"
    readonly property color field: dark ? "#111620" : "#FFFFFF"
    readonly property color stroke: dark ? "#2C3442" : "#DCE3EE"
    readonly property color strokeStrong: dark ? "#3B4557" : "#C4CEDD"
    readonly property color divider: dark ? "#262E3B" : "#E6EBF3"

    // 文字
    readonly property color ink: dark ? "#F2F5FA" : "#111827"
    readonly property color inkSoft: dark ? "#AEB8C9" : "#5B6475"
    readonly property color inkFaint: dark ? "#7C879A" : "#8A94A6"

    // 强调色
    readonly property color accent: dark ? "#4AA3FF" : "#0A84FF"
    readonly property color accentDeep: dark ? "#2F8EF5" : "#0060DF"
    readonly property color accentInk: "#FFFFFF"
    readonly property color accentSoft: dark ? Qt.rgba(0.29, 0.64, 1.0, 0.18) : Qt.rgba(0.04, 0.52, 1.0, 0.10)
    readonly property color indigo: dark ? "#8F8CFF" : "#5856D6"
    readonly property color green: dark ? "#3BD46E" : "#30B84C"
    readonly property color greenSoft: dark ? Qt.rgba(0.23, 0.83, 0.43, 0.18) : Qt.rgba(0.19, 0.72, 0.30, 0.12)
    readonly property color orange: dark ? "#FFB340" : "#FF9F0A"
    readonly property color orangeSoft: dark ? Qt.rgba(1.0, 0.70, 0.25, 0.16) : Qt.rgba(1.0, 0.62, 0.04, 0.12)
    readonly property color red: dark ? "#FF6259" : "#FF3B30"
    readonly property color redSoft: dark ? Qt.rgba(1.0, 0.38, 0.35, 0.18) : Qt.rgba(1.0, 0.23, 0.19, 0.10)
    readonly property color rowHover: dark ? "#222B3A" : "#F2F5FA"

    // 控件
    readonly property color switchOff: dark ? "#3A4352" : "#D6DDE8"
    readonly property color switchThumb: "#FFFFFF"
    readonly property color segmentTrack: dark ? "#242B38" : "#E7ECF4"
    readonly property color segmentIndicator: dark ? "#3A4558" : "#FFFFFF"
    readonly property color sliderTrack: dark ? "#2E3644" : "#DCE3EE"
    readonly property color popup: dark ? "#1B2230" : "#FFFFFF"

    // 日志面板（固定深色，保证代码/输出可读）
    readonly property color logBg: "#11151D"
    readonly property color logText: "#E8EEF8"
    readonly property color logPlaceholder: "#6C7789"

    // 圆角与尺寸
    readonly property int cardRadius: 16
    readonly property int controlRadius: 12
    readonly property int pageMaxWidth: 620
    readonly property int tabBarHeight: 56
    readonly property string mono: "Menlo"
}
