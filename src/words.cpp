// SPDX-License-Identifier: GPL-3.0-or-later
#include "words.h"
#include "rules.h"
#include "text.h"

#include <QHash>
#include <netdb.h>

using namespace Qt::StringLiterals;

QString Words::service(const QString &id)
{
    static const QHash<QString, QString> names{
        {u"kdeconnect"_s, u"KDE Connect"_s}, {u"ssh"_s, u"SSH"_s}, {u"samba"_s, tr("Shared folders (Samba)")}, {u"nfs"_s, tr("Shared folders (NFS)")}, {u"printing"_s, tr("Shared printers")}, {u"web"_s, tr("Web server")},
        {u"mdns"_s, tr("Finding devices (mDNS)")}, {u"ping"_s, tr("Ping")}, {u"rdp"_s, tr("Remote desktop (RDP)")}, {u"vnc"_s, tr("Remote desktop (VNC)")}, {u"syncthing"_s, u"Syncthing"_s}, {u"localsend"_s, u"LocalSend"_s},
        {u"steam"_s, tr("Steam Remote Play")}, {u"minecraft"_s, u"Minecraft"_s}, {u"jellyfin"_s, u"Jellyfin"_s}, {u"torrent"_s, u"BitTorrent"_s}, {u"wireguard"_s, u"WireGuard"_s}};
    return names.value(id, id);
}

QString Words::known(bool udp, int port)
{
    for (const auto &service : Fire::services())
        for (const auto &span : service.spans)
            if (span.udp == udp && port >= span.first && port <= span.last)
                return Words::service(QString::fromLatin1(service.id));
    static QHash<int, QString> named; // /etc/services is read from the start each time
    const int key = port * 2 + udp;
    auto it = named.constFind(key);
    if (it == named.cend()) {
        const servent *entry = getservbyport(htons(quint16(port)), udp ? "udp" : "tcp");
        it = named.insert(key, entry ? Text::name(entry->s_name, 30) : QString());
    }
    return *it;
}

QString Words::port(bool udp, int port)
{
    const QString name = known(udp, port), number = udp ? tr("port %1 (UDP)").arg(port) : tr("port %1").arg(port);
    return name.isEmpty() ? number : u"%1, %2"_s.arg(name, number);
}

QString Words::trouble(const QString &word)
{
    if (word == "gone"_L1)
        return tr("It is turned on, but its rules aren't in the kernel: somebody removed them, or they couldn't be loaded.");
    if (word == "altered"_L1)
        return tr("Another program changed its rules in the kernel.");
    if (word == "file"_L1)
        return tr("The file with your rules is damaged or was changed by somebody who may not. Until you confirm new ones, everything from outside is closed and what you begin works.");
    if (word == "left"_L1)
        return tr("It is turned off, but some of its rules are still in the kernel.");
    if (word == "quiet"_L1)
        return tr("It protects, but the kernel can't tell who was kept out. This often goes away when the computer starts again.");
    return tr("The part that runs as root doesn't answer. The journal of systemd says why: journalctl -u waldrich-firewall-engine");
}

QString Words::failed(const QString &word)
{
    if (word.isEmpty() || word == "done"_L1 || word == "trial"_L1 || word == "denied"_L1)
        return {};
    if (word == "busy"_L1)
        return tr("Another change is being made or tried right now.");
    if (word == "changed"_L1)
        return tr("The rules were changed somewhere else a moment ago. Look at them and try again.");
    if (word == "timer"_L1)
        return tr("systemd can't promise that the change goes back by itself, so nothing was changed.");
    if (word == "kernel"_L1)
        return tr("The kernel didn't take the rules, so nothing was changed. After an update of the kernel the computer has to start again.");
    if (word == "write"_L1)
        return tr("The rules couldn't be written, so nothing is kept. Is the disk full?");
    if (word == "over"_L1)
        return tr("The time was over, and the change went back.");
    if (word == "wrong"_L1)
        return tr("The part that runs as root doesn't understand these rules. Is it of another version? ./install.sh --engine");
    return tr("The part that runs as root doesn't answer.");
}
