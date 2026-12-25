import QtQuick 2.12
import QtQuick.Controls 2.5
import QtQuick.Window 2.2

import StreamingPreferences 1.0
import SystemProperties 1.0
import SdlGamepadKeyNavigation 1.0
import "ConsoleStyle.js" as Style
import "StreamQuality.js" as StreamQuality

// The few settings most people need, each explained in a sentence. Everything
// here is an ordinary preference that SettingsView also shows in full.
FocusScope {
    id: page
    objectName: "simpleSettings"
    focus: true
    readonly property string primaryVerb: qualityCards.activeFocus ? qsTr("Choose") : qsTr("Change")
    readonly property var rows: [qualityCards, hdrRow, vrrRow, fullscreenRow, soundRow, hostSoundRow,
                                 buttonsRow, autoConnectRow, quitRow, advancedRow]

    function visibleRows() { return rows.filter(function(row) { return row.visible }) }
    function focusedRow() {
        var item = Window.activeFocusItem
        while (item && rows.indexOf(item) < 0) item = item.parent
        return item
    }
    function focusContent() {
        var items = visibleRows()
        var wanted = items.indexOf(lastRow) >= 0 ? lastRow : items[0]
        wanted.forceActiveFocus()
    }
    property Item lastRow: null
    function move(delta) {
        var items = visibleRows()
        var next = items.indexOf(focusedRow()) + delta
        if (next < 0) { if (typeof window !== "undefined") window.focusNavigation(); return }
        if (next >= items.length) return
        items[next].forceActiveFocus()
    }
    function reveal(row) {
        var top = row.mapToItem(column, 0, 0).y
        var margin = Style.px(16, Window.window)
        if (row === visibleRows()[0]) scroll.contentY = 0
        else if (top < scroll.contentY + margin) scroll.contentY = top - margin
        else if (top + row.height > scroll.contentY + scroll.height - margin)
            scroll.contentY = Math.min(scroll.contentHeight - scroll.height, top + row.height + margin - scroll.height)
    }
    function primaryAction() {
        var row = focusedRow()
        if (row) row.activateSetting()
        else focusContent()
    }

    onActiveFocusChanged: if (activeFocus && !focusedRow()) focusContent()
    Window.onActiveFocusItemChanged: {
        if (!visible) return
        var row = focusedRow()
        if (row) { lastRow = row; reveal(row) }
    }
    Keys.onUpPressed: move(-1)
    Keys.onDownPressed: move(1)
    Keys.onTabPressed: move(1)
    Keys.onBacktabPressed: move(-1)
    Keys.onReturnPressed: primaryAction()
    Keys.onEnterPressed: primaryAction()

    Component.onCompleted: { SystemProperties.refreshDisplays(); qualityCards.refresh() }
    StackView.onActivated: { SdlGamepadKeyNavigation.setUiNavMode(false); focusContent() }
    StackView.onDeactivating: StreamingPreferences.save()

    ConsoleBackdrop { anchors.fill: parent }
    Flickable {
        id: scroll
        anchors.fill: parent
        contentHeight: column.height + 2 * Style.px(24, page.Window.window)
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: ScrollBar { }
        Column {
            id: column
            y: Style.px(16, page.Window.window)
            width: Math.min(Style.px(920, page.Window.window), parent.width - 2 * Style.px(64, page.Window.window))
            x: Math.round((parent.width - width) / 2)

            ConsoleText { role: "title"; text: qsTr("Settings"); leftPadding: Style.px(16, page.Window.window) }
            ConsoleText {
                role: "secondary"; width: parent.width; wrapMode: Text.Wrap
                leftPadding: Style.px(16, page.Window.window); topPadding: Style.px(4, page.Window.window); bottomPadding: Style.px(20, page.Window.window)
                text: qsTr("For this device only. Changes apply the next time you connect.")
            }

            FocusScope {
                id: qualityCards
                objectName: "pictureQuality"
                width: parent.width; height: cards.height + Style.px(24, page.Window.window)
                activeFocusOnTab: true
                property int cursor: Math.max(0, indexOfMode(StreamingPreferences.uiPictureMode))
                property var choices: []
                function indexOfMode(mode) {
                    for (var i = 0; i < choices.length; ++i) if (choices[i].mode === mode) return i
                    return -1
                }
                function mbps(kbps) { return qsTr("%1 Mbps").arg(Math.round(kbps / 1000)).replace(" ", "\u00a0") }
                function describe(mode) {
                    var picked = StreamQuality.valuesFor(mode, StreamingPreferences, SystemProperties)
                    if (!picked) return ""
                    return qsTr("%1 × %2, %3 FPS, %4").arg(picked.width).arg(picked.height).arg(picked.fps).arg(mbps(picked.bitrateKbps))
                }
                function refresh() {
                    choices = [
                        { mode: StreamQuality.Best, title: qsTr("Best picture"), help: qsTr("Matches this screen. For wired or strong Wi-Fi."), detail: describe(StreamQuality.Best) },
                        { mode: StreamQuality.Balanced, title: qsTr("Balanced"), help: qsTr("Still sharp, and easier on Wi-Fi and battery."), detail: describe(StreamQuality.Balanced) },
                        { mode: StreamQuality.DataSaver, title: qsTr("Slow connection"), help: qsTr("Fewer stutters when you are away from home."), detail: describe(StreamQuality.DataSaver) }
                    ]
                    cursor = Math.max(0, indexOfMode(StreamingPreferences.uiPictureMode))
                }
                function choose(index) {
                    cursor = index
                    StreamingPreferences.uiPictureMode = choices[index].mode
                    StreamQuality.apply(StreamingPreferences, SystemProperties)
                }
                function activateSetting() { choose(cursor) }
                Keys.onLeftPressed: if (cursor > 0) --cursor
                Keys.onRightPressed: if (cursor < choices.length - 1) ++cursor

                Row {
                    id: cards
                    spacing: Style.px(12, page.Window.window)
                    readonly property real cardWidth: (parent.width - 2 * spacing) / 3
                    property real cardHeight: 0
                    Repeater {
                        model: qualityCards.choices
                        delegate: Rectangle {
                            id: card
                            readonly property bool chosen: StreamingPreferences.uiPictureMode === modelData.mode
                            objectName: "pictureChoice" + modelData.mode
                            width: cards.cardWidth
                            height: Math.max(cards.cardHeight, implicitHeight)
                            implicitHeight: cardText.implicitHeight + Style.px(40, page.Window.window)
                            onImplicitHeightChanged: cards.cardHeight = Math.max(cards.cardHeight, implicitHeight)
                            radius: Style.px(10, page.Window.window)
                            color: chosen ? "#18264A" : cardMouse.containsMouse ? Style.raised : Style.surface
                            border.width: chosen ? 2 : 1; border.color: chosen ? Style.primaryHover : Style.outline
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: modelData.title
                            Accessible.description: modelData.help
                            Accessible.checked: chosen
                            Accessible.onPressAction: qualityCards.choose(index)
                            Column {
                                id: cardText
                                x: Style.px(20, page.Window.window); y: Style.px(20, page.Window.window)
                                width: parent.width - 2 * x
                                spacing: Style.px(8, page.Window.window)
                                ConsoleText { width: parent.width; font.weight: Font.DemiBold; text: modelData.title; wrapMode: Text.Wrap }
                                ConsoleText { width: parent.width; role: "secondary"; text: modelData.help; wrapMode: Text.Wrap }
                                ConsoleText { width: parent.width; role: "caption"; text: modelData.detail; wrapMode: Text.Wrap; visible: text.length > 0 }
                            }
                            ConsoleFocus { focused: qualityCards.activeFocus && qualityCards.cursor === index; radius: parent.radius }
                            MouseArea { id: cardMouse; anchors.fill: parent; hoverEnabled: true; onClicked: { qualityCards.forceActiveFocus(); qualityCards.choose(index) } }
                        }
                    }
                }
            }
            ConsoleText {
                objectName: "customPictureNote"
                visible: StreamingPreferences.uiPictureMode === StreamQuality.Custom
                role: "secondary"; width: parent.width; wrapMode: Text.Wrap
                leftPadding: Style.px(16, page.Window.window); bottomPadding: Style.px(16, page.Window.window)
                text: qsTr("Using your own values: %1 × %2 at %3 FPS, %4. Choosing one above replaces them.")
                    .arg(StreamingPreferences.width).arg(StreamingPreferences.height).arg(StreamingPreferences.fps).arg(qualityCards.mbps(StreamingPreferences.bitrateKbps))
            }

            ConsoleCheckBox {
                id: hdrRow; objectName: "simpleHdr"; width: parent.width
                visible: SystemProperties.supportsHdr
                text: qsTr("HDR colors")
                description: qsTr("Brighter highlights and richer color in games that support it. Turn off if the picture looks washed out.")
                checked: StreamingPreferences.enableHdr
                onToggled: StreamingPreferences.enableHdr = checked
            }
            ConsoleCheckBox {
                id: vrrRow; objectName: "simpleVrr"; width: parent.width
                text: qsTr("My screen has variable refresh")
                description: qsTr("Makes motion smoother on G-SYNC, FreeSync, VRR and ProMotion screens. Leave off if you are not sure.")
                checked: StreamingPreferences.enableVrr
                onToggled: { StreamQuality.setVariableRefresh(StreamingPreferences, SystemProperties, checked); qualityCards.refresh() }
            }
            ConsoleCheckBox {
                id: fullscreenRow; objectName: "simpleFullscreen"; width: parent.width
                visible: SystemProperties.hasDesktopEnvironment && !SystemProperties.rendererAlwaysFullScreen
                text: qsTr("Fill the screen while playing")
                description: StreamingPreferences.enableVrr && StreamingPreferences.enableVsync ?
                    qsTr("Variable refresh always fills the screen.") : qsTr("Turn off to play in a window next to your other apps.")
                enabled: !(StreamingPreferences.enableVrr && StreamingPreferences.enableVsync)
                checked: !enabled || StreamingPreferences.windowMode !== StreamingPreferences.WM_WINDOWED
                onToggled: StreamingPreferences.windowMode = checked ? StreamingPreferences.recommendedFullScreenMode : StreamingPreferences.WM_WINDOWED
            }
            SimpleChoiceRow {
                id: soundRow; objectName: "simpleSound"; width: parent.width
                text: qsTr("Speakers")
                description: qsTr("What is connected to this device. Headphones and TVs are usually stereo.")
                choices: [{ text: qsTr("Stereo"), value: StreamingPreferences.AC_STEREO },
                          { text: qsTr("5.1"), value: StreamingPreferences.AC_51_SURROUND },
                          { text: qsTr("7.1"), value: StreamingPreferences.AC_71_SURROUND }]
                value: StreamingPreferences.audioConfig
                onPicked: function(value) { StreamingPreferences.audioConfig = value }
            }
            ConsoleCheckBox {
                id: hostSoundRow; objectName: "simpleHostSound"; width: parent.width
                text: qsTr("Play sound on this device only")
                description: qsTr("Keeps the PC's own speakers quiet while you play from here.")
                checked: !StreamingPreferences.playAudioOnHost
                onToggled: StreamingPreferences.playAudioOnHost = !checked
            }
            ConsoleCheckBox {
                id: buttonsRow; objectName: "simpleFaceButtons"; width: parent.width
                text: qsTr("Nintendo button layout")
                description: qsTr("Swaps A with B and X with Y. Turn on if the buttons in games feel reversed.")
                checked: StreamingPreferences.swapFaceButtons
                onToggled: StreamingPreferences.swapFaceButtons = checked
            }
            ConsoleCheckBox {
                id: autoConnectRow; objectName: "simpleAutoConnect"; width: parent.width
                text: qsTr("Connect when the app opens")
                description: qsTr("Goes straight to the PC you used last, if it is on.")
                checked: StreamingPreferences.uiAutoConnect
                onToggled: StreamingPreferences.uiAutoConnect = checked
            }
            ConsoleCheckBox {
                id: quitRow; objectName: "simpleQuitAfter"; width: parent.width
                text: qsTr("Close the game when I disconnect")
                description: qsTr("Off keeps it running so you can carry on later. On loses anything you have not saved.")
                checked: StreamingPreferences.quitAppAfter
                onToggled: StreamingPreferences.quitAppAfter = checked
            }
            ConsoleCheckBox {
                id: advancedRow; objectName: "showAdvancedSettings"; width: parent.width
                text: qsTr("Show advanced settings")
                description: qsTr("Every option, including codecs, frame pacing, controller tuning and diagnostics.")
                checked: StreamingPreferences.uiAdvancedSettings
                onToggled: if (checked && typeof window !== "undefined") Qt.callLater(window.setAdvancedSettings, true)
            }
        }
    }
}
