// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// What waits on this computer for somebody to connect, and who gets to it.
Item {
    id: page
    required property var app
    readonly property var desk: app.desk
    property alias finder: finder
    readonly property Item home: list
    readonly property bool wide: width > Theme.px(520)

    function menu(item, at) {
        const all = [];
        if (app.editable && ["open", "kept"].includes(item.group)) {
            if (item.group === "kept" || !desk.now.on)
                all.push({ name: qsTr("Let it in…"), glyph: "check", act: () => page.open(item) });
            if (item.group === "open")
                all.push({ name: qsTr("Keep it out"), glyph: "block", act: () => { desk.shut(item.udp, item.port); app.toast(qsTr("It counts when you apply the changes")); } });
        }
        all.push({ name: qsTr("Copy the port"), glyph: "content-copy", act: () => app.copy(String(item.port)) });
        if (item.pid)
            all.push({ name: qsTr("%1, process %2").arg(item.process).arg(item.pid), glyph: "terminal", line: true, off: true, act: () => {} });
        app.menu(all, at);
    }
    function open(item) {
        if (desk.open(item.udp, item.port))
            app.toast(qsTr("Your rules let it in, once they are applied"));
        else
            app.edit(desk.blank(item.udp, item.port));
    }

    Words { id: hero; x: 4; width: parent.width - 4; text: desk.now.on && desk.now.works ? qsTr("What programs wait for, and who gets to them with the rules that are in force now.") : qsTr("What programs wait for. Nothing keeps others out now.") }
    Finder { id: finder; desk: page.desk; list: list; y: hero.height + 12; width: Math.min(Theme.px(300), parent.width); hint: qsTr("Program, service or port") }
    ListView {
        id: list
        anchors { fill: parent; topMargin: finder.y + finder.height + 6 }
        model: page.desk.programs
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        acceptedButtons: Qt.NoButton
        activeFocusOnTab: true
        highlightMoveDuration: 0
        currentIndex: -1
        bottomMargin: 10
        Keys.onReturnPressed: { const it = model.at(currentIndex); if (it.port) page.menu(it, currentItem.mapToItem(null, 60, Theme.px(36))); }
        Keys.onEscapePressed: finder.text = ""
        Keys.onPressed: event => finder.type(event)
        delegate: Column {
            id: row
            required property var item
            required property int index
            readonly property string kind: item.group
            property bool first: false // of its group; asked again when the list was read
            function look() { first = index === 0 || page.desk.programs.at(index - 1).group !== kind; }
            onKindChanged: look()
            Component.onCompleted: look()
            Connections { target: page.desk.programs; function onCounted() { row.look(); } }
            width: list.width
            Text { textFormat: Text.PlainText; visible: row.first; height: Theme.px(34); leftPadding: 8; verticalAlignment: Text.AlignVCenter; color: Theme.dim; font { pixelSize: Theme.px(11); weight: Font.DemiBold } text: ({ unknown: qsTr("Another user confirmed the rules, so it isn't known who gets here"), open: qsTr("Can be reached from the network"), docker: qsTr("Can be reached: Docker lets these in, whatever the rules say"), kept: qsTr("Kept out by the firewall"), inside: qsTr("Only for containers and virtual machines"), self: qsTr("Only for this computer"), temporary: qsTr("For a moment: UDP of programs that wait for an answer") })[row.kind] }
            Item {
                width: parent.width
                height: Theme.px(42)
                Accessible.role: Accessible.ListItem
                Accessible.name: row.item.port + " " + row.item.service + ", " + Say.program(row.item)
                Accessible.onPressAction: page.menu(row.item, mapToItem(null, 60, Theme.px(36)))
                Rectangle { anchors.fill: parent; radius: 11; color: area.containsMouse ? Theme.hover : "transparent"; border.width: row.ListView.isCurrentItem && list.activeFocus ? 2 : 0; border.color: Theme.accent }
                MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.LeftButton | Qt.RightButton; onClicked: mouse => { list.currentIndex = row.index; list.forceActiveFocus(); page.menu(row.item, mapToItem(null, mouse.x, mouse.y)); } }
                Text { id: number; textFormat: Text.PlainText; x: 8; width: Theme.px(52); anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignRight; text: row.item.port; color: ["open", "docker"].includes(row.kind) ? Theme.accent : Theme.dim; font { pixelSize: Theme.px(14); weight: Font.DemiBold; features: ({ "tnum": 1 }) } }
                Text { textFormat: Text.PlainText; x: 16 + Theme.px(52); width: Theme.px(30); anchors.verticalCenter: parent.verticalCenter; text: row.item.udp ? "UDP" : "TCP"; color: Theme.dim; font.pixelSize: Theme.px(10) }
                Picture { id: face; x: 22 + Theme.px(52) + Theme.px(30); anchors.verticalCenter: parent.verticalCenter; size: Theme.px(20); icon: row.item.icon; glyph: row.item.program.startsWith("run:") ? "terminal" : "settings" }
                Text { anchors { left: face.right; leftMargin: 9; right: service.left; rightMargin: 8; verticalCenter: parent.verticalCenter } elide: Text.ElideRight; text: Say.program(row.item); textFormat: Text.PlainText; color: Theme.text; font.pixelSize: Theme.px(13) }
                Text { id: service; anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter } width: Math.min(implicitWidth, parent.width * 0.42); horizontalAlignment: Text.AlignRight; elide: Text.ElideRight; textFormat: Text.PlainText; color: Theme.dim; font.pixelSize: Theme.px(11); text: [row.item.service, page.wide && row.kind === "open" && page.desk.now.on ? ({ all: qsTr("everybody"), local: qsTr("the local network"), some: qsTr("some addresses") })[row.item.who] ?? "" : ""].filter(t => t).join("  ·  ") }
            }
        }
    }
    Thumb { list: list }
    Column {
        visible: list.count === 0
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(list.y + 40, parent.height * 0.5)
        spacing: 10
        Glyph { anchors.horizontalCenter: parent.horizontalCenter; size: Theme.px(40); name: finder.text ? "search" : "lock"; color: Theme.faint }
        Text { textFormat: Text.PlainText; text: finder.text ? qsTr("Nothing found") : qsTr("No program waits for a connection"); color: Theme.dim; font.pixelSize: Theme.px(13) }
    }
}
