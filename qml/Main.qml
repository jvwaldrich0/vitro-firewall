// SPDX-License-Identifier: GPL-3.0-or-later
import QtCore
import QtQuick
import QtQuick.Dialogs
import QtQuick.Window

Window {
    id: window
    required property var desk // Desk
    readonly property string page: desk.page
    readonly property var pages: [{ id: "firewall", name: qsTr("Firewall"), glyph: "shield" }, { id: "rules", name: qsTr("Rules"), glyph: "lock" }, { id: "programs", name: qsTr("Programs"), glyph: "apps" }, { id: "options", name: qsTr("Options"), glyph: "settings" }]
    readonly property bool filled: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property bool compact: width < Theme.px(760) // the pages are at the top, without a side
    readonly property int sideWidth: compact ? 0 : Theme.px(200)
    readonly property bool sheetOpen: [question, picker, trial, starter, editor].some(s => s.open)
    readonly property bool editable: desk.now.answers === true && !desk.now.foreign && !desk.now.trial && !desk.busy // with the engine there, and nothing on its way
    readonly property Item sight: page === "firewall" ? firewall.item : page === "rules" ? rules.item : page === "programs" ? programs.item : options.item

    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    title: (pages.find(p => p.id === page)?.name ?? "") + " — Firewall"
    width: 1080
    height: 740
    minimumWidth: Math.max(380, Theme.px(380))
    minimumHeight: Math.max(480, Math.min(Theme.px(480), Screen.desktopAvailableHeight * 0.9))
    visible: true

    function come(wanted) {
        visibility === Window.Minimized ? showNormal() : show();
        raise();
        requestActivate();
        if (pages.some(p => p.id === wanted))
            go(wanted);
    }
    function go(where) {
        if (where !== page) {
            desk.page = where;
            turn.restart();
        }
        Qt.callLater(rest);
    }
    function rest() { (sight?.home ?? stage).forceActiveFocus(); }
    function toast(text, glyph, action, run) { note.show(text, glyph, action, run); }
    function menu(all, at) { picker.show(all, -1, i => all[i].act(), at); }
    function pick(all, current, at, done) { picker.show(all, current, done, at); }
    function ask(title, text, answers, glyph) { question.ask(title, text, answers, glyph); }
    function copy(text) { desk.copy(text); toast(qsTr("Copied: %1").arg(text), "content-copy"); }
    function edit(rule) { editor.begin(rule); }
    function turnOn() { desk.now.set || desk.dirty && desk.nets.every(n => n.chosen || !n.id) ? apply(true) : starter.begin(); }
    function apply(on) {
        const risks = desk.risks(on);
        if (risks.length)
            question.ask(on && !desk.now.on ? qsTr("Before it is turned on") : qsTr("Before it changes"), risks.join("\n\n"), [{ name: qsTr("Try it for 20 seconds"), note: qsTr("It goes back by itself unless you confirm it."), glyph: "shield", act: () => desk.apply(on) }], "warning");
        else
            desk.apply(on);
    }
    function turnOff() { question.ask(qsTr("Turn off the firewall?"), qsTr("Everybody in the same network gets to the programs that wait for connections. Your rules are kept."), [{ name: qsTr("Turn it off"), glyph: "shield", danger: true, act: () => desk.turnOff() }], "warning"); }
    function exportRules() { writer.active = true; writer.item.open(); }
    function importRules() { reader.active = true; reader.item.open(); }

    readonly property url documents: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
    Loader {
        id: writer
        active: false
        sourceComponent: FileDialog { title: qsTr("Save the rules"); fileMode: FileDialog.SaveFile; currentFolder: window.documents; defaultSuffix: "json"; nameFilters: [qsTr("Rules (*.json)")]; onAccepted: window.desk.exportTo(selectedFile) ? window.toast(qsTr("Saved")) : window.toast(qsTr("The file can't be written"), "error") }
    }
    Loader {
        id: reader
        active: false
        sourceComponent: FileDialog { title: qsTr("Read rules"); currentFolder: window.documents; nameFilters: [qsTr("Rules (*.json)")]; onAccepted: window.desk.importFrom(selectedFile) ? window.toast(qsTr("Read. Look at them, and apply them.")) : window.toast(qsTr("These aren't rules of Firewall. Nothing was changed."), "error") }
    }

    Binding { target: window.desk; property: "watched"; value: eye.open }
    Connections {
        target: window.desk
        function onSaid(text, good) { window.toast(text, good ? "check-circle" : "error"); }
        function onOver() { window.toast(qsTr("Nobody answered, so it went back"), "refresh"); }
    }
    Eye { id: eye; window: window }
    Frame { id: frame; window: window; radius: 12 }
    Component.onCompleted: Qt.callLater(rest)

    component Key: Shortcut { enabled: !window.sheetOpen }
    Shortcut { sequences: [StandardKey.Quit, StandardKey.Close]; onActivated: window.close() }
    Key { sequences: [StandardKey.Find]; onActivated: window.sight?.finder?.input.forceActiveFocus() }
    Key { sequence: "F5"; onActivated: window.desk.refresh() }
    Key { sequences: [StandardKey.New]; enabled: !window.sheetOpen && window.editable; onActivated: { window.go("rules"); Qt.callLater(() => window.edit(window.desk.blank())); } }
    Key { sequences: [StandardKey.Save]; enabled: !window.sheetOpen && bar.shown; onActivated: bar.go() }
    Repeater {
        model: window.pages
        Item { required property int index; required property var modelData; Key { sequence: "Ctrl+" + (index + 1); onActivated: window.go(modelData.id) } }
    }

    Rectangle {
        anchors.fill: parent
        radius: window.filled ? 0 : 12
        color: Theme.glass(frame.blur)
        border.width: window.filled ? 0 : 1
        border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.13) : Qt.rgba(0, 0, 0, 0.1)
    }
    Rectangle {
        visible: !window.compact
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: window.filled ? 0 : 1 }
        width: window.sideWidth - 1
        topLeftRadius: window.filled ? 0 : 11
        bottomLeftRadius: topLeftRadius
        color: Theme.side()
        Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.line }
    }
    MouseArea { // any empty spot moves the window
        anchors.fill: parent
        property point from
        onPressed: mouse => { from = Qt.point(mouse.x, mouse.y); }
        onPositionChanged: mouse => {
            if (pressed && Math.hypot(mouse.x - from.x, mouse.y - from.y) > 5)
                window.startSystemMove();
        }
        onDoubleClicked: mouse => {
            if (mouse.y < 18 + Theme.px(30))
                window.filled ? window.showNormal() : window.showMaximized();
        }
    }
    Side { visible: !window.compact; enabled: !window.sheetOpen; width: window.sideWidth; height: parent.height; app: window }

    Item {
        id: main
        enabled: !window.sheetOpen // or Tab would leave the sheet
        anchors { fill: parent; leftMargin: window.compact ? 12 : window.sideWidth + 16; rightMargin: window.compact ? 12 : 16; topMargin: 12; bottomMargin: window.compact ? 12 : 16 }
        Text { textFormat: Text.PlainText; x: window.compact ? 72 : 4; height: Theme.px(30); verticalAlignment: Text.AlignVCenter; width: corner.x - x - 8; elide: Text.ElideRight; text: window.pages.find(p => p.id === window.page)?.name ?? ""; color: Theme.text; font { pixelSize: Theme.px(window.compact ? 15 : 19); weight: Font.DemiBold } }
        Row {
            id: corner
            anchors.right: parent.right
            spacing: 2
            Repeater {
                model: window.compact ? window.pages : []
                GlyphButton { required property var modelData; width: Theme.px(30); height: width; glyph: modelData.glyph; label: modelData.name; active: window.page === modelData.id; onClicked: window.go(modelData.id) }
            }
        }
        FocusScope {
            id: stage
            anchors { fill: parent; topMargin: 10 + Theme.px(30); bottomMargin: bar.height ? bar.height + 8 : 0 }
            transform: Translate { id: slide }
            ParallelAnimation {
                id: turn
                NumberAnimation { target: stage; property: "opacity"; from: 0.2; to: 1; duration: Theme.calm; easing.type: Easing.OutCubic }
                NumberAnimation { target: slide; property: "y"; from: 10; to: 0; duration: Theme.calm; easing.type: Easing.OutCubic }
            }
            component Place: Loader { // each page is made when it is first seen
                required property string kind
                property bool met: false
                readonly property bool on: window.page === kind
                onOnChanged: if (on) met = true
                Component.onCompleted: if (on) met = true
                anchors.fill: parent
                active: on || met
                visible: on
                enabled: on
            }
            Place { id: firewall; kind: "firewall"; sourceComponent: FirewallPage { app: window } }
            Place { id: rules; kind: "rules"; sourceComponent: RulesPage { app: window } }
            Place { id: programs; kind: "programs"; sourceComponent: ProgramsPage { app: window } }
            Place { id: options; kind: "options"; sourceComponent: OptionsPage { app: window } }
        }
        Rectangle { // what was changed and isn't in force yet
            id: bar
            readonly property bool shown: window.desk.dirty && window.editable
            function go() { window.desk.now.set || window.desk.now.on ? window.apply(window.desk.now.on) : window.turnOn(); }
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: shown ? Math.max(Theme.px(52), about.height + 20) : 0
            visible: height > 0
            clip: true
            radius: 16
            color: Theme.sheet
            border.color: Qt.alpha(Theme.accent, 0.5)
            Behavior on height { NumberAnimation { duration: Theme.calm; easing.type: Easing.OutCubic } }
            Text { id: about; textFormat: Text.PlainText; anchors { left: parent.left; leftMargin: 16; right: ways.left; rightMargin: 10; verticalCenter: parent.verticalCenter } wrapMode: Text.Wrap; text: window.compact ? qsTr("Not applied yet") : qsTr("Your changes aren't in force yet"); color: Theme.text; font.pixelSize: Theme.px(13) }
            Row {
                id: ways
                anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                spacing: 8
                PillButton { text: qsTr("Discard"); onClicked: window.desk.discard() }
                PillButton { objectName: "apply"; primary: true; text: window.desk.now.on ? qsTr("Apply…") : window.desk.now.set ? qsTr("Keep…") : qsTr("Turn on…"); onClicked: bar.go() }
            }
        }
    }
    WindowButtons { x: 18; y: 2.5 + Theme.px(15); window: window }

    Toast { id: note; z: 60; lift: 18 }
    RuleSheet { id: editor; app: window; z: 20 }
    FirstSheet { id: starter; app: window; z: 20 }
    TrialSheet { id: trial; app: window; open: window.desk.now.trial === true && window.desk.now.mine === true }
    AskSheet { id: question; app: window }
    Picker { id: picker; onClosed: window.rest() }

    Repeater { // the edges resize the window
        model: window.filled ? [] : [Qt.TopEdge, Qt.BottomEdge, Qt.LeftEdge, Qt.RightEdge, Qt.TopEdge | Qt.LeftEdge, Qt.TopEdge | Qt.RightEdge, Qt.BottomEdge | Qt.LeftEdge, Qt.BottomEdge | Qt.RightEdge]
        MouseArea {
            required property int modelData
            readonly property bool atLeft: modelData & Qt.LeftEdge
            readonly property bool atRight: modelData & Qt.RightEdge
            readonly property bool atTop: modelData & Qt.TopEdge
            readonly property bool atBottom: modelData & Qt.BottomEdge
            readonly property bool corner: (atLeft || atRight) && (atTop || atBottom)
            readonly property int thick: corner ? 10 : 5
            x: atRight ? window.width - thick : atLeft ? 0 : 10
            y: atBottom ? window.height - thick : atTop ? 0 : 10
            width: atLeft || atRight ? thick : window.width - 20
            height: atTop || atBottom ? thick : window.height - 20
            cursorShape: !corner ? (atLeft || atRight ? Qt.SizeHorCursor : Qt.SizeVerCursor) : atLeft === atTop ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
            onPressed: window.startSystemResize(modelData)
        }
    }
}
