// SPDX-License-Identifier: GPL-3.0-or-later
pragma Singleton
import QtQuick

// What the pages say in the same words.
QtObject {
    readonly property string engine: "./install.sh --engine"
    readonly property string rescue: "sudo /usr/local/libexec/waldrich-firewall/waldrich-firewall-engine off"
    // A program that can't be seen is told by whose it is
    function program(item) {
        const key = item.program ?? "";
        return key.startsWith("mine:") ? qsTr("Yours, but hidden") : key.startsWith("user:") ? (item.name === "root" ? qsTr("System (root)") : qsTr("System (%1)").arg(item.name)) : item.name ?? "";
    }
    function where(rule) { return rule.home && rule.away ? qsTr("in every network") : rule.home ? qsTr("at home") : qsTr("in public networks"); }
    function from(rule) { // or to
        return rule.from === "any" ? (rule.out ? qsTr("to anywhere") : qsTr("from anywhere")) : rule.from === "local" ? (rule.out ? qsTr("to the local network") : qsTr("from the local network")) : (rule.out ? qsTr("to %1") : qsTr("from %1")).arg(rule.address);
    }
    function network(net) { return net.name || qsTr("A network that isn't here now"); }
}
