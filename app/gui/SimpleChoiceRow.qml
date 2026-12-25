import QtQuick 2.9
import QtQuick.Window 2.2
import "ConsoleStyle.js" as Style

// One setting with a few named choices, all visible at once.
FocusScope {
    id: row
    property string text: ""
    property string description: ""
    // [{ text, value }]
    property var choices: []
    property var value
    signal picked(var value)

    readonly property int currentIndex: {
        for (var i = 0; i < choices.length; ++i) if (choices[i].value === value) return i
        return -1
    }
    function step(delta) {
        var next = Math.max(0, Math.min(choices.length - 1, currentIndex + delta))
        if (next !== currentIndex) picked(choices[next].value)
    }
    function activateSetting() { picked(choices[(currentIndex + 1) % choices.length].value) }

    implicitHeight: Math.max(labels.implicitHeight, segments.height) + Style.px(32, Window.window)
    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: text + (currentIndex >= 0 ? ", " + choices[currentIndex].text : "")
    Accessible.description: description
    Accessible.onPressAction: activateSetting()
    Keys.onLeftPressed: step(-1)
    Keys.onRightPressed: step(1)

    Rectangle {
        anchors.fill: parent; radius: Style.px(6, row.Window.window)
        color: row.activeFocus ? Style.control : "transparent"
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Style.outline }
        ConsoleFocus { focused: row.activeFocus; radius: parent.radius }
    }
    Column {
        id: labels
        x: Style.px(16, row.Window.window)
        anchors.verticalCenter: parent.verticalCenter
        width: segments.x - x - Style.px(24, row.Window.window)
        spacing: Style.px(8, row.Window.window)
        ConsoleText { width: parent.width; text: row.text; wrapMode: Text.Wrap }
        ConsoleText { width: parent.width; role: "secondary"; text: row.description; wrapMode: Text.Wrap }
    }
    Row {
        id: segments
        anchors.right: parent.right; anchors.rightMargin: Style.px(16, row.Window.window)
        anchors.verticalCenter: parent.verticalCenter
        Repeater {
            model: row.choices
            delegate: Rectangle {
                readonly property bool current: row.currentIndex === index
                width: label.implicitWidth + Style.px(32, row.Window.window)
                height: Style.px(44, row.Window.window)
                radius: Style.px(6, row.Window.window)
                color: current ? Style.primary : mouse.containsMouse ? Style.control : "transparent"
                border.width: current ? 0 : 1; border.color: Style.outline
                ConsoleText { id: label; anchors.centerIn: parent; role: "secondary"; color: parent.current ? "white" : Style.muted; text: modelData.text }
                MouseArea {
                    id: mouse
                    anchors.fill: parent; hoverEnabled: true
                    onClicked: { row.forceActiveFocus(); row.picked(modelData.value) }
                }
            }
        }
    }
}
