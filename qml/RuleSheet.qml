// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// One rule, new or old.
Sheet {
    id: sheet
    required property var app
    readonly property var desk: app.desk
    property var rule: ({})
    property var services: []
    property string wrong
    readonly property bool out: rule.out === true
    readonly property string service: rule.service ?? ""
    glyph: rule.allow ? (out ? "upload" : "download") : "block"
    tint: rule.allow ? Theme.good : Theme.danger
    title: rule.index < 0 ? qsTr("New rule") : qsTr("Edit rule")
    cardWidth: Theme.px(500)
    first: service ? null : ports.input
    onDismissed: app.rest()
    onAccepted: save()
    function begin(item) {
        services = desk.services();
        rule = Object.assign({}, item);
        ports.text = item.ports ?? "";
        address.text = item.address ?? "";
        wrong = "";
        open = true;
    }
    function set(changes) { rule = Object.assign({}, rule, changes); wrong = ""; }
    function save() {
        wrong = desk.save(rule.index, Object.assign({}, rule, { ports: ports.text, address: address.text }));
        if (wrong)
            return (wrong === "address" ? address.input : wrong === "ports" ? ports.input : null)?.forceActiveFocus();
        open = false;
        app.rest();
    }
    component Head: Text { width: parent.width; textFormat: Text.PlainText; color: Theme.dim; font { pixelSize: Theme.px(11); weight: Font.DemiBold } topPadding: 4 }
    component Pick: Chip { enter: false; tint: Theme.accent; Accessible.checkable: true; Accessible.checked: set }

    Flow {
        width: parent.width
        spacing: 6
        Pick { glyph: "check"; text: sheet.out ? qsTr("Let out") : qsTr("Let in"); tint: Theme.good; set: sheet.rule.allow === true; onClicked: sheet.set({ allow: true }) }
        Pick { glyph: "block"; text: sheet.out ? qsTr("Don't let out") : qsTr("Keep out"); tint: Theme.danger; set: sheet.rule.allow === false; onClicked: sheet.set({ allow: false }) }
        Item { width: 10; height: Theme.px(28) }
        Pick { glyph: "download"; text: qsTr("From the network"); set: !sheet.out; onClicked: sheet.set({ out: false }) }
        Pick { glyph: "upload"; text: qsTr("From this computer"); set: sheet.out; onClicked: sheet.set({ out: true }) }
    }
    Head { text: qsTr("What") }
    Flow {
        width: parent.width
        spacing: 6
        Pick { id: which; objectName: "service"; glyph: "keyboard-arrow-down"; set: sheet.service !== ""; text: sheet.services.find(s => s.id === sheet.service)?.name ?? qsTr("A known service…"); onClicked: sheet.app.pick(sheet.services.map(s => ({ name: s.name, symbol: s.spans })), sheet.services.findIndex(s => s.id === sheet.service), which.mapToItem(null, 0, which.height + 4), i => { sheet.set({ service: sheet.services[i].id }); which.forceActiveFocus(); }) }
        Pick { text: qsTr("Ports"); set: sheet.service === ""; onClicked: { sheet.set({ service: "" }); ports.input.forceActiveFocus(); } }
    }
    Words { visible: sheet.service !== ""; text: sheet.services.find(s => s.id === sheet.service)?.spans || qsTr("Answers when somebody asks whether this computer is there") }
    Row {
        visible: sheet.service === ""
        width: parent.width
        spacing: 6
        TextBox { id: ports; width: parent.width - 2 * (tcp.width + 6); label: qsTr("Port or range"); hint: "8000-8010"; onEdited: sheet.wrong = ""; onAccepted: sheet.save(); border.color: sheet.wrong === "ports" ? Theme.danger : input.activeFocus ? Theme.accent : Theme.line }
        Pick { id: tcp; anchors.verticalCenter: parent.verticalCenter; text: "TCP"; set: sheet.rule.tcp === true; onClicked: sheet.set({ tcp: !sheet.rule.tcp }) }
        Pick { anchors.verticalCenter: parent.verticalCenter; text: "UDP"; set: sheet.rule.udp === true; onClicked: sheet.set({ udp: !sheet.rule.udp }) }
    }
    Head { text: sheet.out ? qsTr("To where") : qsTr("From where") }
    Flow {
        width: parent.width
        spacing: 6
        Pick { glyph: "lan"; text: qsTr("The local network"); set: sheet.rule.from === "local"; onClicked: sheet.set({ from: "local" }) }
        Pick { glyph: "public"; text: qsTr("Anywhere"); set: sheet.rule.from === "any"; onClicked: sheet.set({ from: "any" }) }
        Pick { text: qsTr("One address"); set: sheet.rule.from === "only"; onClicked: { sheet.set({ from: "only" }); address.input.forceActiveFocus(); } }
    }
    TextBox { id: address; visible: sheet.rule.from === "only"; width: parent.width; label: qsTr("Address or range"); hint: "192.168.1.20, 10.0.0.0/8, fd00::/8"; onEdited: sheet.wrong = ""; onAccepted: sheet.save(); border.color: sheet.wrong === "address" ? Theme.danger : input.activeFocus ? Theme.accent : Theme.line }
    Head { text: qsTr("In which networks") }
    Flow {
        width: parent.width
        spacing: 6
        Pick { glyph: "home"; text: qsTr("Home"); tint: Theme.good; set: sheet.rule.home === true; onClicked: sheet.set({ home: !sheet.rule.home }) }
        Pick { glyph: "public"; text: qsTr("Public"); tint: Theme.warning; set: sheet.rule.away === true; onClicked: sheet.set({ away: !sheet.rule.away }) }
    }
    Words { visible: sheet.wrong !== ""; color: Theme.danger; text: ({ ports: qsTr("A port is a number from 1 to 65535, or two with a hyphen between them, for TCP, UDP or both."), address: qsTr("That isn't an address. For example 192.168.1.20, or 192.168.1.0/24 for a range."), networks: qsTr("Choose at least one kind of network."), many: qsTr("There are too many rules.") })[sheet.wrong] ?? "" }
    buttons: [
        PillButton { objectName: "save"; primary: true; text: sheet.rule.index < 0 ? qsTr("Add") : qsTr("Done"); onClicked: sheet.save() },
        PillButton { text: qsTr("Cancel"); onClicked: sheet.dismiss() }
    ]
}
