import QtQuick 2.12
import QtQuick.Controls 2.5
import QtQuick.Window 2.2

import AppModel 1.0
import StreamingPreferences 1.0
import SdlGamepadKeyNavigation 1.0
import "ConsoleStyle.js" as Style

// Games the user owns in Steam or Xbox that are not ready to play yet.
// GameServer does the installing; this page asks for it and shows progress.
FocusScope {
    id: page
    objectName: "installGames"
    focus: true
    property CompanionLibrary library
    property string hostName: ""
    property string notice: ""
    readonly property var filters: [""].concat(library ? library.sources : [])
    readonly property string primaryVerb: search.activeFocus ? qsTr("Type") : filterRow.activeFocus ? qsTr("Show") :
        canInstall(games.current) ? (games.current.state === "available" ? qsTr("Install") : qsTr("Try again")) : qsTr("Select")

    function sourceName(source) {
        return source === "" ? qsTr("All") : source === "steam" ? "Steam" : source === "xbox" ? "Xbox" : source
    }
    function canInstall(game) {
        return !!game && !!library && library.installAvailable &&
               (game.state === "available" || game.state === "needs-attention")
    }
    function sizeText(bytes) {
        return bytes >= 1e9 ? qsTr("%1 GB").arg((bytes / 1e9).toFixed(bytes < 1e10 ? 1 : 0)) : qsTr("%1 MB").arg(Math.max(1, Math.round(bytes / 1e6)))
    }
    function stateText(state, progress, sizeBytes, message) {
        if (state === "requesting") return qsTr("Asking the PC to install…")
        if (state === "queued") return qsTr("Waiting to download")
        if (state === "downloading") return progress >= 0 ? qsTr("Downloading, %1%").arg(Math.floor(progress * 100)) : qsTr("Downloading")
        if (state === "installing") return qsTr("Installing")
        if (state === "paused") return message || qsTr("Paused in Steam")
        if (state === "needs-attention") return message || qsTr("Confirm it on the PC")
        return sizeBytes > 0 ? sizeText(sizeBytes) : ""
    }
    function install() {
        if (!canInstall(games.current)) return
        notice = ""
        library.install(games.current.id)
    }
    function primaryAction() {
        if (search.activeFocus) search.openKeyboard()
        else if (filterRow.activeFocus) filterRow.choose()
        else install()
    }
    function focusList() {
        if (games.count > 0) games.forceActiveFocus()
        else filterRow.forceActiveFocus()
    }

    StackView.onActivated: { SdlGamepadKeyNavigation.setUiNavMode(false); library.refreshStore(); focusList() }
    StackView.onDeactivating: { library.search = ""; library.source = "" }
    Timer { interval: 5000; repeat: true; running: page.visible && !!page.library; onTriggered: page.library.refreshStore() }
    Connections {
        target: page.library
        function onInstallAnswered(name, state, message, error) {
            page.notice = error ? qsTr("%1: %2").arg(name).arg(error) :
                state === "needs-attention" ? qsTr("%1: %2").arg(name).arg(message || qsTr("Almost there. Connect to choose where it goes on %1.").arg(page.hostName)) :
                qsTr("%1 will install on %2. You can leave this page.").arg(name).arg(page.hostName)
        }
    }

    ConsoleBackdrop { anchors.fill: parent }
    Item {
        id: content
        readonly property real margin: Style.px(64, page.Window.window)
        x: Math.round((parent.width - width) / 2); y: Style.px(16, page.Window.window)
        width: Math.min(Style.px(960, page.Window.window), parent.width - 2 * margin)
        height: parent.height - y

        Column {
            id: header
            width: parent.width; spacing: Style.px(12, page.Window.window)
            ConsoleText { role: "title"; text: qsTr("Get more games") }
            ConsoleText {
                objectName: "installNotice"
                role: "secondary"; width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                text: page.notice || page.library && page.library.error || qsTr("Games you own that are not on %1 yet. They appear in your library when they are ready.").arg(page.hostName)
            }
            Item {
                width: parent.width; height: search.height
                Row {
                    id: filterRow
                    objectName: "installFilters"
                    property int cursor: 0
                    spacing: Style.px(8, page.Window.window)
                    anchors.verticalCenter: parent.verticalCenter
                    activeFocusOnTab: true
                    function choose() { page.library.source = page.filters[cursor] || "" }
                    onActiveFocusChanged: if (activeFocus) cursor = Math.max(0, page.filters.indexOf(page.library.source))
                    Keys.onLeftPressed: if (cursor > 0) --cursor
                    Keys.onRightPressed: { if (cursor < page.filters.length - 1) ++cursor; else search.forceActiveFocus() }
                    Keys.onUpPressed: if (typeof window !== "undefined") window.focusNavigation()
                    Keys.onDownPressed: if (games.count > 0) games.forceActiveFocus()
                    Keys.onReturnPressed: choose()
                    Keys.onEnterPressed: choose()
                    Keys.onSpacePressed: choose()
                    Repeater {
                        model: page.filters
                        delegate: Rectangle {
                            readonly property bool chosen: !!page.library && page.library.source === modelData
                            width: filterLabel.implicitWidth + Style.px(32, page.Window.window)
                            height: Style.px(40, page.Window.window); radius: height / 2
                            color: chosen ? Style.text : filterMouse.containsMouse ? Style.raised : Style.surface
                            border.width: chosen ? 0 : 1; border.color: Style.outline
                            Accessible.role: Accessible.Button
                            Accessible.name: filterLabel.text
                            Accessible.onPressAction: page.library.source = modelData
                            ConsoleText { id: filterLabel; anchors.centerIn: parent; role: "secondary"; textFormat: Text.PlainText; color: parent.chosen ? Style.background : Style.text; text: page.sourceName(modelData) }
                            ConsoleFocus { focused: filterRow.activeFocus && filterRow.cursor === index; radius: parent.radius }
                            MouseArea { id: filterMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { filterRow.forceActiveFocus(); filterRow.cursor = index; filterRow.choose() } }
                        }
                    }
                }
                ConsoleTextField {
                    id: search
                    objectName: "installSearch"
                    anchors.right: parent.right
                    width: Math.min(Style.px(300, page.Window.window), parent.width - filterRow.width - Style.px(24, page.Window.window))
                    height: Style.px(44, page.Window.window)
                    leftPadding: Style.px(16, page.Window.window); rightPadding: leftPadding
                    verticalAlignment: Text.AlignVCenter
                    color: Style.text
                    background: Rectangle {
                        radius: Style.px(6, page.Window.window); color: Style.surface; border.color: Style.outline
                        ConsoleFocus { focused: search.activeFocus; radius: parent.radius }
                    }
                    ConsoleText { x: parent.leftPadding; anchors.verticalCenter: parent.verticalCenter; role: "secondary"; text: qsTr("Search"); visible: !search.text }
                    Accessible.name: qsTr("Search")
                    onTextChanged: if (page.library) page.library.search = text
                    Keys.onUpPressed: if (typeof window !== "undefined") window.focusNavigation()
                    Keys.onDownPressed: page.focusList()
                    Keys.onLeftPressed: function(event) { if (cursorPosition === 0) filterRow.forceActiveFocus(); else event.accepted = false }
                }
            }
        }
        ListView {
            id: games
            objectName: "installList"
            anchors.top: header.bottom; anchors.topMargin: Style.px(12, page.Window.window)
            anchors.bottom: parent.bottom
            width: parent.width
            clip: true; activeFocusOnTab: true
            boundsBehavior: Flickable.StopAtBounds
            highlightMoveDuration: StreamingPreferences.uiReducedMotion ? 0 : 120
            model: page.library
            // Rows keep their place when progress changes, so read the current
            // one again whenever the library or the selection moves.
            property var current: ({})
            property string currentId: ""
            function refreshCurrent() { current = page.library && currentIndex >= 0 ? page.library.get(currentIndex) : ({}); currentId = current.id || "" }
            onCurrentIndexChanged: refreshCurrent()
            onCountChanged: refreshCurrent()
            Connections {
                target: page.library
                function onDataChanged() { games.refreshCurrent() }
                function onModelAboutToBeReset() { games.resetId = games.currentId }
                function onModelReset() { Qt.callLater(games.restoreCurrent) }
            }
            property string resetId: ""
            function restoreCurrent() {
                var row = page.library.indexOfGame(resetId)
                currentIndex = count === 0 ? -1 : Math.max(0, row)
                refreshCurrent()
                if (count === 0 && activeFocus) filterRow.forceActiveFocus()
            }
            Keys.onUpPressed: { if (currentIndex > 0) --currentIndex; else filterRow.forceActiveFocus() }
            Keys.onDownPressed: if (currentIndex < count - 1) ++currentIndex
            Keys.onReturnPressed: page.install()
            Keys.onEnterPressed: page.install()
            Keys.onSpacePressed: page.install()
            ScrollBar.vertical: ScrollBar { }
            delegate: Rectangle {
                id: row
                readonly property bool actionable: page.canInstall({ state: model.state })
                width: games.width; height: Style.px(80, page.Window.window)
                radius: Style.px(6, page.Window.window)
                color: games.activeFocus && games.currentIndex === index ? Style.control : "transparent"
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Style.outline }
                MouseArea { anchors.fill: parent; onClicked: { games.forceActiveFocus(); games.currentIndex = index } }
                Column {
                    x: Style.px(16, page.Window.window); anchors.verticalCenter: parent.verticalCenter
                    width: action.x - x - Style.px(16, page.Window.window)
                    spacing: Style.px(4, page.Window.window)
                    ConsoleText { width: parent.width; text: model.name; textFormat: Text.PlainText; elide: Text.ElideRight }
                    ConsoleText {
                        readonly property string detail: page.stateText(model.state, model.progress, model.sizeBytes, model.message)
                        width: parent.width; role: "caption"; textFormat: Text.PlainText; elide: Text.ElideRight
                        color: model.state === "needs-attention" ? Style.text : Style.muted
                        text: page.sourceName(model.source) + (detail ? "  ·  " + detail : "")
                    }
                    Rectangle {
                        visible: model.state === "downloading" && model.progress >= 0
                        width: parent.width; height: Style.px(4, page.Window.window); radius: height / 2; color: Style.outline
                        Rectangle { width: parent.width * Math.max(0, model.progress); height: parent.height; radius: parent.radius; color: Style.primaryHover }
                    }
                }
                ConsoleButton {
                    id: action
                    objectName: "installButton"
                    visible: row.actionable
                    primary: games.activeFocus && games.currentIndex === index
                    anchors.right: parent.right; anchors.rightMargin: Style.px(16, page.Window.window); anchors.verticalCenter: parent.verticalCenter
                    height: Style.px(44, page.Window.window)
                    activeFocusOnTab: false; focusPolicy: Qt.NoFocus
                    text: model.state === "available" ? qsTr("Install") : qsTr("Try again")
                    onClicked: { games.forceActiveFocus(); games.currentIndex = index; games.refreshCurrent(); page.install() }
                }
                ConsoleFocus { focused: games.activeFocus && games.currentIndex === index; radius: parent.radius }
            }
        }
        ConsoleText {
            objectName: "installEmpty"
            anchors.top: games.top; anchors.topMargin: Style.px(24, page.Window.window)
            visible: games.count === 0
            width: parent.width; role: "secondary"; wrapMode: Text.Wrap
            text: !page.library || !page.library.loaded ? (page.library && page.library.error ? "" : qsTr("Loading your games…")) :
                  page.library.search ? qsTr("No game matches “%1”.").arg(page.library.search) : qsTr("Everything you own is already installed.")
        }
    }
}
