// SPDX-License-Identifier: GPL-3.0-or-later
#include "kernel.h"

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <linux/if.h>
#include <linux/if_link.h>
#include <linux/inet_diag.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <linux/sock_diag.h>
#include <sys/socket.h>
#include <unistd.h>

namespace
{
// from net/tcp_states.h, that only the kernel has; netinet/tcp.h doesn't go together with linux/tcp.h
enum { TCP_ESTABLISHED = 1, TCP_LISTEN = 10 };

// One question whose answer is a list. Calls back for each message; false when the list isn't whole.
template<typename Each>
bool dump(int protocol, quint16 type, const void *body, size_t size, const Each &each)
{
    const int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, protocol);
    if (fd < 0)
        return false;
    const timeval wait{2, 0};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    const int room = 1 << 20;
    setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &room, sizeof room);
    alignas(NLMSG_ALIGNTO) char out[256]{};
    auto *head = reinterpret_cast<nlmsghdr *>(out);
    head->nlmsg_len = NLMSG_LENGTH(size);
    head->nlmsg_type = type;
    head->nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
    head->nlmsg_seq = 1;
    memcpy(NLMSG_DATA(head), body, size);
    bool good = send(fd, out, head->nlmsg_len, 0) == ssize_t(head->nlmsg_len), more = good;
    alignas(NLMSG_ALIGNTO) static thread_local char in[1 << 16];
    while (more) {
        sockaddr_nl from{};
        socklen_t length = sizeof from;
        const ssize_t got = recvfrom(fd, in, sizeof in, MSG_TRUNC, reinterpret_cast<sockaddr *>(&from), &length);
        if (got < 0 && errno == EINTR)
            continue;
        if (got <= 0 || got > ssize_t(sizeof in)) {
            good = false;
            break;
        }
        if (from.nl_pid != 0) // only the kernel
            continue;
        int left = int(got);
        for (auto *m = reinterpret_cast<nlmsghdr *>(in); NLMSG_OK(m, left); m = NLMSG_NEXT(m, left)) {
            if (m->nlmsg_flags & NLM_F_DUMP_INTR)
                good = false;
            if (m->nlmsg_type == NLMSG_DONE || m->nlmsg_type == NLMSG_ERROR) {
                good = good && m->nlmsg_type == NLMSG_DONE;
                more = false;
                break;
            }
            each(m);
        }
    }
    close(fd);
    return good;
}

template<typename Each>
void attributes(const void *first, int left, const Each &each)
{
    for (auto *a = static_cast<const rtattr *>(first); RTA_OK(a, left); a = RTA_NEXT(a, left))
        each(a->rta_type & NLA_TYPE_MASK, RTA_DATA(a), int(RTA_PAYLOAD(a)));
}

template<typename T>
T number(const void *from)
{
    T out;
    memcpy(&out, from, sizeof out);
    return out;
}

bool socketOf(const nlmsghdr *m, Kernel::Socket &out)
{
    if (m->nlmsg_len < NLMSG_LENGTH(sizeof(inet_diag_msg)))
        return false;
    const auto *d = static_cast<const inet_diag_msg *>(NLMSG_DATA(m));
    const bool six = d->idiag_family == AF_INET6;
    if (!six && d->idiag_family != AF_INET)
        return false;
    out.own = Ip::read(d->id.idiag_src, six);
    out.peer = Ip::read(d->id.idiag_dst, six);
    out.ownPort = ntohs(d->id.idiag_sport);
    out.peerPort = ntohs(d->id.idiag_dport);
    out.link = int(d->id.idiag_if);
    out.user = d->idiag_uid;
    out.inode = d->idiag_inode;
    return true;
}
}

QList<Kernel::Link> Kernel::links()
{
    QList<Link> out;
    ifinfomsg ask{};
    dump(NETLINK_ROUTE, RTM_GETLINK, &ask, sizeof ask, [&](const nlmsghdr *m) {
        if (m->nlmsg_type != RTM_NEWLINK || m->nlmsg_len < NLMSG_LENGTH(sizeof(ifinfomsg)))
            return;
        const auto *d = static_cast<const ifinfomsg *>(NLMSG_DATA(m));
        Link link{.index = d->ifi_index, .up = bool(d->ifi_flags & IFF_UP) && bool(d->ifi_flags & IFF_RUNNING), .loop = bool(d->ifi_flags & IFF_LOOPBACK)};
        attributes(IFLA_RTA(d), int(m->nlmsg_len - NLMSG_LENGTH(sizeof *d)), [&](int type, const void *data, int size) {
            if (type == IFLA_IFNAME)
                link.name = QString::fromUtf8(static_cast<const char *>(data), qstrnlen(static_cast<const char *>(data), size));
            else if (type == IFLA_LINKINFO)
                attributes(data, size, [&](int type, const void *data, int size) {
                    if (type == IFLA_INFO_KIND)
                        link.kind = QByteArray(static_cast<const char *>(data), qstrnlen(static_cast<const char *>(data), size));
                });
        });
        out << link;
    });
    return out;
}

QList<Kernel::Address> Kernel::addresses()
{
    QList<Address> out;
    ifaddrmsg ask{};
    dump(NETLINK_ROUTE, RTM_GETADDR, &ask, sizeof ask, [&](const nlmsghdr *m) {
        if (m->nlmsg_type != RTM_NEWADDR || m->nlmsg_len < NLMSG_LENGTH(sizeof(ifaddrmsg)))
            return;
        const auto *d = static_cast<const ifaddrmsg *>(NLMSG_DATA(m));
        if (d->ifa_family != AF_INET && d->ifa_family != AF_INET6)
            return;
        const bool six = d->ifa_family == AF_INET6;
        Address address{.link = int(d->ifa_index), .ip = {}};
        bool local = false;
        attributes(IFA_RTA(d), int(m->nlmsg_len - NLMSG_LENGTH(sizeof *d)), [&](int type, const void *data, int size) {
            // in a tunnel IFA_ADDRESS is the other side
            if (size == (six ? 16 : 4) && (type == IFA_LOCAL || (type == IFA_ADDRESS && !local))) {
                address.ip = Ip::read(data, six);
                local = local || type == IFA_LOCAL;
            }
        });
        out << address;
    });
    return out;
}

bool Kernel::sockets(QList<Socket> &out)
{
    bool good = true;
    for (const int protocol : {IPPROTO_TCP, IPPROTO_UDP})
        for (const int family : {AF_INET, AF_INET6}) {
            inet_diag_req_v2 ask{};
            ask.sdiag_family = family;
            ask.sdiag_protocol = protocol;
            // a connection that is ending isn't in use any more
            ask.idiag_states = protocol == IPPROTO_TCP ? 1u << TCP_ESTABLISHED | 1u << TCP_LISTEN : ~0u;
            good &= dump(NETLINK_SOCK_DIAG, SOCK_DIAG_BY_FAMILY, &ask, sizeof ask, [&](const nlmsghdr *m) {
                if (m->nlmsg_type != SOCK_DIAG_BY_FAMILY)
                    return;
                Socket one;
                if (!socketOf(m, one))
                    return;
                one.kind = protocol == IPPROTO_TCP ? Socket::Tcp : Socket::Udp;
                one.listening = one.kind == Socket::Tcp ? static_cast<const inet_diag_msg *>(NLMSG_DATA(m))->idiag_state == TCP_LISTEN : one.peerPort == 0;
                out << one;
            });
        }
    return good;
}
