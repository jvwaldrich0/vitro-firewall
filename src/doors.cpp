// SPDX-License-Identifier: GPL-3.0-or-later
#include "doors.h"
#include "text.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QFile>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace
{
constexpr auto Nm = "org.freedesktop.NetworkManager"_L1;

QVariant ask(const QString &path, const QString &interface, const QString &property)
{
    auto call = QDBusMessage::createMethodCall(Nm, path, u"org.freedesktop.DBus.Properties"_s, u"Get"_s);
    call.setAutoStartService(false);
    call << QString(Nm + interface) << property;
    const QDBusMessage reply = QDBusConnection::systemBus().call(call, QDBus::Block, 400);
    return reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty() ? reply.arguments().constFirst().value<QDBusVariant>().variant() : QVariant();
}

QStringList paths(const QVariant &value)
{
    QStringList out;
    if (value.canConvert<QDBusArgument>())
        for (const auto &path : qdbus_cast<QList<QDBusObjectPath>>(value.value<QDBusArgument>()))
            out << path.path();
    return out;
}

bool withoutPassword(const QString &active)
{
    const QString point = ask(active, u".Connection.Active"_s, u"SpecificObject"_s).value<QDBusObjectPath>().path();
    const QVariant wpa = ask(point, u".AccessPoint"_s, u"WpaFlags"_s), rsn = ask(point, u".AccessPoint"_s, u"RsnFlags"_s), flags = ask(point, u".AccessPoint"_s, u"Flags"_s);
    constexpr uint Privacy = 1, Secret = 0x100 | 0x200 | 0x400 | 0x2000; // a password, or a name and a password
    const uint both = wpa.toUInt() | rsn.toUInt();
    return wpa.isValid() && rsn.isValid() && flags.isValid() && !(both & Secret) && !(flags.toUInt() & Privacy && !both);
}

std::pair<int, int> temporary()
{
    QFile file(u"/proc/sys/net/ipv4/ip_local_port_range"_s);
    const auto words = file.open(QIODevice::ReadOnly) ? file.readAll().simplified().split(' ') : QByteArrayList();
    return words.size() == 2 ? std::pair(words[0].toInt(), words[1].toInt()) : std::pair(32768, 60999);
}
}

QList<Net> Doors::networks()
{
    QList<Net> out;
    const auto links = Kernel::links();
    const QString active = u".Connection.Active"_s;
    for (const QString &path : paths(ask(u"/org/freedesktop/NetworkManager"_s, QString(), u"ActiveConnections"_s))) {
        const QString type = ask(path, active, u"Type"_s).toString();
        for (const QString &device : paths(ask(path, active, u"Devices"_s))) {
            Net net;
            net.interface = ask(device, u".Device"_s, u"IpInterface"_s).toString();
            if (net.interface.isEmpty())
                net.interface = ask(device, u".Device"_s, u"Interface"_s).toString();
            const auto link = std::ranges::find(links, net.interface, &Kernel::Link::name);
            if (link == links.cend() || link->loop || Fire::inner(net.interface.toStdString()) || std::ranges::any_of(out, [&](const Net &n) { return n.interface == net.interface; }))
                continue;
            net.link = link->index;
            net.id = ask(path, active, u"Uuid"_s).toString();
            net.name = Text::name(ask(path, active, u"Id"_s).toString().toUtf8(), 60);
            net.wifi = type == "802-11-wireless"_L1;
            net.open = net.wifi && withoutPassword(path);
            net.tunnel = type == "vpn"_L1 || type == "wireguard"_L1 || type == "tun"_L1;
            out << net;
        }
    }
    // an interface that NetworkManager doesn't know of
    const auto addresses = Kernel::addresses();
    for (const auto &link : links) {
        const bool known = std::ranges::any_of(out, [&](const Net &n) { return n.link == link.index; });
        const bool used = std::ranges::any_of(addresses, [&](const auto &a) { return a.link == link.index && !a.ip.linkLocal(); });
        if (!known && used && link.up && !link.loop && link.kind != "veth" && !Fire::inner(link.name.toStdString()))
            out << Net{.link = link.index, .interface = link.name, .id = {}, .name = link.name, .tunnel = link.kind == "wireguard" || link.kind == "tun"};
    }
    return out;
}

QString Doors::nameOf(const QString &id)
{
    const QString settings = u"/org/freedesktop/NetworkManager/Settings"_s;
    auto call = QDBusMessage::createMethodCall(Nm, settings, Nm + ".Settings"_L1, u"GetConnectionByUuid"_s);
    call.setAutoStartService(false);
    call << id;
    const QDBusMessage found = QDBusConnection::systemBus().call(call, QDBus::Block, 400);
    if (found.type() != QDBusMessage::ReplyMessage || found.arguments().isEmpty())
        return {};
    call = QDBusMessage::createMethodCall(Nm, found.arguments().constFirst().value<QDBusObjectPath>().path(), Nm + ".Settings.Connection"_L1, u"GetSettings"_s);
    const QDBusMessage reply = QDBusConnection::systemBus().call(call, QDBus::Block, 400);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return {};
    const auto all = qdbus_cast<QMap<QString, QVariantMap>>(reply.arguments().constFirst().value<QDBusArgument>());
    return Text::name(all[u"connection"_s][u"id"_s].toString().toUtf8(), 60);
}

void Doors::look()
{
    nets = networks();
    const auto links = Kernel::links();
    const auto addresses = Kernel::addresses();
    QList<Kernel::Socket> sockets;
    if (!Kernel::sockets(sockets))
        return; // what was there before is nearer to the truth than a part of it
    QSet<quint32> inodes;
    for (const auto &s : std::as_const(sockets))
        if (s.listening && s.inode)
            inodes << s.inode;
    m_programs.look(inodes);
    const auto [first, last] = temporary();
    doors.clear();
    uses.clear();
    for (const auto &s : std::as_const(sockets)) {
        if (!s.listening)
            continue;
        const Owner *known = m_programs.of(s.inode);
        Door door{.udp = s.kind == Kernel::Socket::Udp, .port = s.ownPort, .owner = known ? *known : Programs::user(s.user), .where = Door::Outside};
        door.temporary = door.udp && s.ownPort >= first && s.ownPort <= last;
        int link = s.link;
        if (s.own.loopback())
            door.where = Door::Self;
        else if (!s.own.any() && !s.own.group())
            for (const auto &a : addresses)
                if (a.ip == s.own)
                    link = a.link;
        if (link && door.where == Door::Outside) {
            door.links = {link};
            const auto it = std::ranges::find(links, link, &Kernel::Link::index);
            if (it != links.cend())
                door.where = it->loop ? Door::Self : Fire::inner(it->name.toStdString()) ? Door::Inside : Door::Outside;
        }
        // the same one for IPv4 and IPv6, or on several addresses, is one
        const auto same = std::ranges::find_if(doors, [&](const Door &d) { return d.udp == door.udp && d.port == door.port && d.owner.key == door.owner.key; });
        if (same == doors.end()) {
            doors << door;
        } else {
            if (door.where > same->where)
                same->links = door.links;
            else if (door.where == same->where)
                same->links = same->links.isEmpty() || door.links.isEmpty() ? QList<int>() : same->links + door.links;
            same->where = qMax(same->where, door.where);
        }
    }
    for (const auto &s : std::as_const(sockets)) {
        if (s.listening || s.kind != Kernel::Socket::Tcp || s.peer.loopback() || s.peer == s.own || !listens(false, s.ownPort))
            continue;
        for (const auto &a : addresses)
            if (a.ip == s.own && std::ranges::any_of(nets, [&](const Net &n) { return n.link == a.link; })) {
                uses << Use{s.ownPort, a.link, s.peer};
                break;
            }
    }
}

bool Doors::listens(bool udp, int port) const { return at(udp, port); }

const Door *Doors::at(bool udp, int port) const
{
    const auto it = std::ranges::find_if(doors, [&](const Door &d) { return d.udp == udp && d.port == port && d.where != Door::Self; });
    return it == doors.cend() ? nullptr : &*it;
}

bool Doors::home(int link, const Fire::Config &config) const
{
    const auto it = std::ranges::find(nets, link, &Net::link);
    return it == nets.cend() ? config.other : config.home(it->id.toStdString());
}

Fire::Reach Doors::reach(const Door &door, const Fire::Config &config) const
{
    auto most = Fire::Nobody;
    bool any = false;
    for (const Net &net : nets)
        if (door.links.isEmpty() || door.links.contains(net.link)) {
            any = true;
            most = qMax(most, Fire::reach(config, config.home(net.id.toStdString()), door.udp, quint16(door.port)));
        }
    return any ? most : Fire::reach(config, config.other, door.udp, quint16(door.port)); // without a network now, in an unknown one
}
