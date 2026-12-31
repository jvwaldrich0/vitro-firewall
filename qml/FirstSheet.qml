// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// The first time: which networks are home, and what will be let in.
Sheet {
    id: sheet
    required property var app
    readonly property var desk: app.desk
    property var picks: ({}) // by network
    readonly property var here: desk.nets.filter(n => n.here && n.id)
    glyph: "shield"
    title: qsTr("Turn on the firewall")
    cardWidth: Theme.px(520)
    onDismissed: app.rest()
    function begin() {
        const all = {};
        for (const net of here)
            all[net.id] = net.chosen ? net.home : !net.open && !net.tunnel;
        picks = all;
        open = true;
    }
    Words { visible: sheet.here.length > 0; color: Theme.text; font.pixelSize: Theme.px(13); text: qsTr("Where are you? At home your phone and the other computers find this one. In a public network nobody does.") }
    Repeater {
        model: sheet.here
        Line {
            id: line
            required property var modelData
            text: Say.network(modelData)
            note: [modelData.interface, modelData.tunnel ? qsTr("VPN") : "", modelData.open ? qsTr("Wi-Fi without a password") : ""].filter(t => t).join("  ·  ")
            Pair { enter: false; home: sheet.picks[line.modelData.id] === true; onPicked: home => { sheet.picks = Object.assign({}, sheet.picks, { [line.modelData.id]: home }); } }
        }
    }
    Card {
        title: qsTr("What will be so")
        Words { text: qsTr("• What you begin works as always: internet, VPN, printers, updates.") }
        Words { text: qsTr("• From outside, at home, your rules let in: %1. Everything else stays out.").arg(rules()); function rules() { const all = []; for (let i = 0; i < sheet.desk.rules.count; ++i) { const r = sheet.desk.rules.at(i); if (!r.out && r.allow) all.push(r.name); } return all.join(", ") || qsTr("nothing"); } }
        Words { text: qsTr("• Containers and virtual machines go on as they are.") }
        Words { text: qsTr("• First it is only a trial of 20 seconds. Without your answer it goes back by itself.") }
    }
    buttons: [
        PillButton { objectName: "begin"; primary: true; text: qsTr("Turn on…"); onClicked: { for (const id in sheet.picks) sheet.desk.setNetwork(id, sheet.picks[id]); sheet.open = false; sheet.app.apply(true); } },
        PillButton { text: qsTr("Cancel"); onClicked: sheet.dismiss() }
    ]
}
