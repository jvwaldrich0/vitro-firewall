// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <array>

// An address of either kind. An IPv4 one inside of IPv6 is an IPv4 one.
struct Ip {
    std::array<uchar, 16> bytes{};
    bool six = false;

    static Ip read(const void *bytes, bool six);
    bool any() const; // 0.0.0.0 or ::
    bool loopback() const;
    bool group() const; // multicast or broadcast
    bool linkLocal() const;
    QString text() const;
    bool operator==(const Ip &) const = default;
};

// What the kernel says to anybody who asks, over netlink. Nothing here needs a right, and nothing is sent to the network.
namespace Kernel
{
struct Link {
    int index = 0;
    QString name;
    QByteArray kind; // "bridge", "veth", "wireguard", "tun"...; hardware has none
    bool up = false, loop = false;
};
struct Address {
    int link = 0;
    Ip ip;
};
struct Socket {
    enum Kind { Tcp, Udp };
    Kind kind = Tcp;
    bool listening = false; // TCP that waits, or UDP that isn't tied to one other side
    Ip own, peer;
    quint16 ownPort = 0, peerPort = 0;
    int link = 0; // tied to one interface
    uint user = 0;
    quint32 inode = 0; // none after its program closed it
};

QList<Link> links();
QList<Address> addresses();
bool sockets(QList<Socket> &out); // false: the kernel didn't answer, or only a part of it
}
