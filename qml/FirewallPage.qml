// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// Whether it protects, and what kind of networks these are.
Page {
    id: page
    required property var app
    readonly property var desk: app.desk
    readonly property var now: desk.now
    readonly property Item home: button.visible ? button : page
    readonly property string kind: !now.known ? "asking" : !now.installed ? "missing" : !now.answers ? "silent" : now.on && !now.works ? "broken" : now.trial ? "trial" : now.on ? "on" : "off"
    readonly property color tint: kind === "on" ? Theme.good : kind === "trial" ? Theme.accent : kind === "asking" ? Theme.dim : kind === "off" ? Theme.warning : Theme.danger

    Card {
        tint: Qt.alpha(page.tint, 0.35)
        Row {
            width: parent.width
            spacing: 16
            Rectangle {
                id: shield
                width: Theme.px(60)
                height: width
                radius: 20
                color: Qt.alpha(page.tint, 0.18)
                Behavior on color { ColorAnimation { duration: Theme.calm } }
                Glyph { anchors.centerIn: parent; size: Theme.px(34); name: "shield"; color: page.tint; opacity: page.kind === "on" || page.kind === "trial" ? 1 : 0.55 }
                Glyph { visible: name !== ""; anchors.centerIn: parent; size: Theme.px(17); name: page.kind === "on" ? "check" : page.kind === "off" || page.kind === "missing" ? "close" : ""; color: Theme.dark ? "#101012" : "#ffffff" }
            }
            Column {
                width: parent.width - shield.width - 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Text { objectName: "title"; textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap; color: Theme.text; font { pixelSize: Theme.px(20); weight: Font.DemiBold } text: ({ asking: qsTr("Looking…"), missing: qsTr("Nothing is protected yet"), silent: qsTr("It isn't known whether anything is protected"), broken: qsTr("The firewall isn't protecting"), trial: page.now.on ? qsTr("The firewall is on trial") : "", on: qsTr("The firewall is on"), off: qsTr("The firewall is off") })[page.kind] }
                Words { text: ({ asking: "", missing: qsTr("The part of this app that runs as root isn't installed. Install it from the folder of the app. It asks for your password, and turns nothing on:"), silent: page.now.said, broken: page.now.said, trial: page.now.mine ? qsTr("Look whether everything still works, and answer.") : qsTr("Another window or the notice of the desktop waits for the answer. Without one it goes back by itself."), on: page.now.said || qsTr("From the network only comes in what your rules let in. What you begin yourself works as always."), off: qsTr("Whoever is in the same network gets to every program that waits for connections.") })[page.kind] }
            }
        }
        Command { visible: page.kind === "missing"; app: page.app; text: Say.engine }
        Flow {
            visible: ["on", "off", "broken"].includes(page.kind) && !page.now.foreign
            width: parent.width
            layoutDirection: Qt.RightToLeft
            spacing: 8
            PillButton { id: button; objectName: "power"; enabled: !page.desk.busy; primary: page.kind !== "on"; text: page.kind === "on" ? qsTr("Turn off…") : page.kind === "off" ? qsTr("Turn on…") : qsTr("Load the rules again"); onClicked: page.kind === "on" ? page.app.turnOff() : page.app.turnOn() }
            PillButton { visible: page.kind === "broken"; enabled: !page.desk.busy; text: qsTr("Turn off…"); onClicked: page.app.turnOff() }
        }
        Words { visible: page.desk.busy; color: Theme.accent; text: qsTr("Waiting for the password…") }
    }
    Card {
        visible: page.now.foreign === true
        title: qsTr("The rules are of another user")
        Words { text: qsTr("Whoever confirmed them sees them. With the password of an administrator you see them too, and can change them.") }
        PillButton { text: qsTr("Show them…"); onClicked: page.desk.borrow() }
    }
    Card {
        visible: (page.now.others ?? []).length > 0
        tint: Qt.alpha(Theme.warning, 0.4)
        title: qsTr("Another firewall works here too")
        Words { text: qsTr("%1 also decides what comes in. Firewall leaves it alone. What one of them keeps out stays out, whatever the other lets in, so use only one of them.").arg((page.now.others ?? []).join(", ")) }
    }
    Card {
        title: qsTr("Networks")
        Words { text: qsTr("At home others may reach what your rules say. In public networks, as in a café, nobody reaches anything unless a rule says so.") }
        Repeater {
            model: page.desk.nets
            Line {
                id: line
                required property var modelData
                objectName: "network"
                text: Say.network(modelData)
                note: [modelData.here ? modelData.interface : qsTr("not here now"), modelData.tunnel ? qsTr("VPN") : "", modelData.open ? qsTr("Wi-Fi without a password") : "", modelData.id ? "" : qsTr("not of NetworkManager, so it can't be recognized")].filter(t => t).join("  ·  ")
                Pair { enabled: line.modelData.id !== "" && page.app.editable; opacity: enabled ? 1 : 0.5; home: line.modelData.home; onPicked: home => page.desk.setNetwork(line.modelData.id, home) }
            }
        }
        Words { visible: page.desk.nets.length === 0; text: qsTr("This computer isn't in a network now.") }
    }
    Card {
        id: reached
        title: page.desk.found.open ? qsTr("%n program(s) can be reached", "", page.desk.found.open) : qsTr("No program can be reached")
        Words { text: page.desk.found.kept ? qsTr("%n more kept out by the firewall.", "", page.desk.found.kept) : page.kind === "on" ? "" : qsTr("That is what listens now. Any program may begin to listen at any time.") }
        PillButton { text: qsTr("Show programs"); onClicked: page.app.go("programs") }
    }
    Card {
        visible: page.now.forwarded > 0
        title: qsTr("Ports of containers don't go through these rules")
        Words { text: qsTr("Docker sends %n port(s) on to its containers before the rules see them. To keep one to this computer, publish it as 127.0.0.1:8080:80.", "", page.now.forwarded ?? 0) }
    }
}
