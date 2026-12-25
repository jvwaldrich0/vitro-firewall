// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

Page {
    id: page
    required property var app
    readonly property var desk: app.desk
    readonly property Item home: page
    component Own: Toggle {
        required property string name
        enabled: page.app.editable
        on: page.desk.draft[name] === true
        onToggled: on => page.desk.choose(name, on)
    }
    Card {
        title: qsTr("From the network")
        Line { text: qsTr("New networks are home networks"); note: qsTr("Better off: a network that you never saw is then a public one."); Own { name: "other"; label: qsTr("New networks are home networks") } }
        Line { text: qsTr("At home everybody may come in"); note: qsTr("Only what a rule blocks stays out."); Own { name: "homeOpen"; label: qsTr("At home everybody may come in") } }
        Line { text: qsTr("In public networks everybody may come in"); note: qsTr("Then the firewall does next to nothing there."); tint: page.desk.draft.awayOpen ? Theme.warning : Theme.text; Own { name: "awayOpen"; label: qsTr("In public networks everybody may come in") } }
        Line { text: qsTr("Containers and virtual machines reach this computer"); note: qsTr("Those of Docker, Podman, libvirt, LXC and Incus. Their own way to the internet doesn't change with this."); Own { name: "inside"; label: qsTr("Containers and virtual machines reach this computer") } }
    }
    Card {
        title: qsTr("From this computer")
        Line { text: qsTr("Programs may connect to anything"); note: qsTr("Only what a rule blocks stays in. Off, only what a rule lets out works, besides names, time and addresses of the network. A program can't be blocked by its name: the kernel doesn't know a safe way."); Own { name: "outOpen"; label: qsTr("Programs may connect to anything") } }
    }
    Card {
        title: qsTr("Notices")
        Line { text: qsTr("Say who was kept out"); note: qsTr("With the port, the address and the program that waits there. A few at a time, however many there are."); Own { name: "notices"; label: qsTr("Say who was kept out") } }
    }
    Card {
        title: qsTr("Rules in a file")
        Words { text: qsTr("To have them on another computer, or to go back to them. Which networks are home isn't in it.") }
        Flow {
            width: parent.width
            spacing: 8
            PillButton { text: qsTr("Save to a file…"); glyph: "download"; onClicked: page.app.exportRules() }
            PillButton { visible: page.app.editable; text: qsTr("Read from a file…"); glyph: "upload"; onClicked: page.app.importRules() }
        }
    }
    Card {
        title: qsTr("If the network is gone")
        Words { text: qsTr("A change that nobody confirms goes back by itself after 20 seconds, also when this window or the computer stops. If something is wrong later, press Ctrl+Alt+F3, sign in, and turn the firewall off:") }
        Command { app: page.app; text: Say.rescue }
        Words { text: "Vitro Firewall " + Qt.application.version }
    }
}
