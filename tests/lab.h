// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The rules are only ever loaded here: in a network namespace that this process makes for itself before anything else, with no
// way out and no interface but its own. When that can't be made, the tests that need it are skipped, and say so.
// A cable leads to a second namespace, the other computers: 192.168.88.1 and fd00:88::1 at home, 203.0.113.50 and 2001:db8::50
// on the internet.
// Modules of the kernel are the only thing that is shared with the real computer. Rules that would make the kernel load one more
// are tried where it is there already, or everywhere with WALDRICH_FIREWALL_MODULES=1 (in a virtual machine).

#include "kernel.h"
#include "nft.h"

#include <QTest>
#include <arpa/inet.h>
#include <fcntl.h>
#include <linux/capability.h>
#include <linux/ipv6.h>
#include <linux/rtnetlink.h>
#include <linux/veth.h>
#include <net/if.h>
#include <net/route.h>
#include <poll.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

namespace Lab
{
inline QByteArray trouble = "Lab::enter() wasn't called";
inline ino_t outside = 0; // the network that isn't ours

inline ino_t network()
{
    struct stat info{};
    return stat("/proc/self/ns/net", &info) == 0 ? info.st_ino : 0;
}

inline bool put(const char *path, const QByteArray &text)
{
    const int fd = open(path, O_WRONLY | O_CLOEXEC);
    const bool good = fd >= 0 && write(fd, text.constData(), size_t(text.size())) == text.size();
    if (fd >= 0)
        close(fd);
    return good;
}

// Before anything else in main(): a process with threads can't do it.
inline bool enter()
{
    const auto uid = QByteArray::number(geteuid()), gid = QByteArray::number(getegid());
    outside = network();
    if (!outside || unshare(CLONE_NEWUSER | CLONE_NEWNET) != 0) {
        trouble = "no network of its own could be made here (user namespaces are off)";
        return false;
    }
    put("/proc/self/setgroups", "deny");
    if (!put("/proc/self/uid_map", uid + ' ' + uid + " 1") || !put("/proc/self/gid_map", gid + ' ' + gid + " 1"))
        qFatal("the namespace isn't usable");
    const auto links = Kernel::links();
    if (network() == outside || links.size() != 1 || !links.constFirst().loop)
        qFatal("this isn't an empty network: %d interfaces", int(links.size()));
    // the programs that are started from here may change this network too
    __user_cap_header_struct head{_LINUX_CAPABILITY_VERSION_3, 0};
    __user_cap_data_struct caps[2]{};
    if (syscall(SYS_capget, &head, caps) != 0)
        qFatal("no capabilities");
    caps[0].inheritable |= 1u << CAP_NET_ADMIN;
    if (syscall(SYS_capset, &head, caps) != 0 || prctl(PR_CAP_AMBIENT, PR_CAP_AMBIENT_RAISE, CAP_NET_ADMIN, 0, 0) != 0)
        qFatal("the right over the network can't be passed on");
    if (std::string why; !Nft::run("list ruleset", &why)) {
        trouble = "nftables doesn't work in a namespace here: " + QByteArray::fromStdString(why).simplified();
        return false;
    }
    trouble.clear();
    return true;
}

// The kernel has it already, or this is a machine where it may load it
inline bool has(const char *module) { return qEnvironmentVariableIsSet("WALDRICH_FIREWALL_MODULES") || access((QByteArray("/sys/module/") + module).constData(), F_OK) == 0; }

// ---- The cable

inline void up(const char *name)
{
    const int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    ifreq ask{};
    qstrncpy(ask.ifr_name, name, IFNAMSIZ);
    ioctl(fd, SIOCGIFFLAGS, &ask);
    ask.ifr_flags |= IFF_UP;
    if (ioctl(fd, SIOCSIFFLAGS, &ask) != 0)
        qFatal("%s doesn't go up: %s", name, strerror(errno));
    close(fd);
}

inline void address(const char *name, const char *ip, int prefix)
{
    const bool six = strchr(ip, ':');
    const int fd = socket(six ? AF_INET6 : AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (six) {
        in6_ifreq ask{};
        inet_pton(AF_INET6, ip, &ask.ifr6_addr);
        ask.ifr6_prefixlen = quint32(prefix);
        ask.ifr6_ifindex = int(if_nametoindex(QByteArray(name).split(':').constFirst().constData()));
        if (ioctl(fd, SIOCSIFADDR, &ask) != 0)
            qFatal("no address %s: %s", ip, strerror(errno));
    } else {
        ifreq ask{};
        qstrncpy(ask.ifr_name, name, IFNAMSIZ);
        auto *in = reinterpret_cast<sockaddr_in *>(&ask.ifr_addr);
        in->sin_family = AF_INET;
        inet_pton(AF_INET, ip, &in->sin_addr);
        if (ioctl(fd, SIOCSIFADDR, &ask) != 0)
            qFatal("no address %s: %s", ip, strerror(errno));
        in->sin_addr.s_addr = htonl(~quint32(0) << (32 - prefix));
        ioctl(fd, SIOCSIFNETMASK, &ask);
    }
    close(fd);
}

inline void routes(const char *four, const char *six, const char *name)
{
    const int a = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0), b = socket(AF_INET6, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    rtentry way{};
    for (sockaddr *one : {&way.rt_dst, &way.rt_genmask, &way.rt_gateway})
        one->sa_family = AF_INET;
    inet_pton(AF_INET, four, &reinterpret_cast<sockaddr_in *>(&way.rt_gateway)->sin_addr);
    way.rt_flags = RTF_UP | RTF_GATEWAY;
    in6_rtmsg far{};
    inet_pton(AF_INET6, six, &far.rtmsg_gateway);
    far.rtmsg_flags = RTF_UP | RTF_GATEWAY;
    far.rtmsg_metric = 1;
    far.rtmsg_ifindex = int(if_nametoindex(name));
    if (ioctl(a, SIOCADDRT, &way) != 0 || ioctl(b, SIOCADDRT, &far) != 0)
        qFatal("no way out: %s", strerror(errno));
    close(a);
    close(b);
}

inline bool cable(pid_t other, const char *own, const char *far)
{
    QByteArray out(NLMSG_LENGTH(sizeof(ifinfomsg)), '\0');
    const auto open = [&](quint16 type, const QByteArray &data = {}) {
        const rtattr head{quint16(RTA_LENGTH(data.size())), type};
        const qsizetype at = out.size();
        out += QByteArray(reinterpret_cast<const char *>(&head), sizeof head) + data;
        out.resize(qsizetype(NLMSG_ALIGN(out.size())), '\0');
        return at;
    };
    const auto shut = [&](qsizetype at) { reinterpret_cast<rtattr *>(out.data() + at)->rta_len = quint16(out.size() - at); };
    open(IFLA_IFNAME, QByteArray(own, qstrlen(own) + 1));
    const auto info = open(IFLA_LINKINFO);
    open(IFLA_INFO_KIND, QByteArray("veth", 5));
    const auto data = open(IFLA_INFO_DATA), peer = open(VETH_INFO_PEER);
    out += QByteArray(sizeof(ifinfomsg), '\0');
    open(IFLA_IFNAME, QByteArray(far, qstrlen(far) + 1));
    open(IFLA_NET_NS_PID, QByteArray(reinterpret_cast<const char *>(&other), sizeof other));
    shut(peer), shut(data), shut(info);
    auto *head = reinterpret_cast<nlmsghdr *>(out.data());
    head->nlmsg_len = quint32(out.size());
    head->nlmsg_type = RTM_NEWLINK;
    head->nlmsg_flags = NLM_F_REQUEST | NLM_F_CREATE | NLM_F_EXCL | NLM_F_ACK;
    const int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_ROUTE);
    alignas(8) char in[1024];
    const bool good = send(fd, out.constData(), size_t(out.size()), 0) == out.size() && recv(fd, in, sizeof in, 0) >= ssize_t(NLMSG_LENGTH(sizeof(nlmsgerr))) && reinterpret_cast<nlmsghdr *>(in)->nlmsg_type == NLMSG_ERROR && static_cast<nlmsgerr *>(NLMSG_DATA(reinterpret_cast<nlmsghdr *>(in)))->error == 0;
    close(fd);
    return good;
}

inline socklen_t place(sockaddr_storage &out, const char *ip, int port)
{
    out = {};
    if (strchr(ip, ':')) {
        auto *six = reinterpret_cast<sockaddr_in6 *>(&out);
        six->sin6_family = AF_INET6;
        six->sin6_port = htons(quint16(port));
        inet_pton(AF_INET6, ip, &six->sin6_addr);
        return sizeof *six;
    }
    auto *four = reinterpret_cast<sockaddr_in *>(&out);
    four->sin_family = AF_INET;
    four->sin_port = htons(quint16(port));
    inet_pton(AF_INET, ip, &four->sin_addr);
    return sizeof *four;
}

struct Wish { // what the other computer is told to do
    char kind = 0; // t: connect by TCP, u: send a word by UDP, p: ping, l: wait for connections, s: say something over the last one, a: one more address
    char from[INET6_ADDRSTRLEN] = "", to[INET6_ADDRSTRLEN] = "";
    int port = 0, wait = 200, own = 0;
};
inline int tell[2]{-1, -1}, hear[2]{-1, -1};
inline pid_t there = 0;

inline char carry(const Wish &w) // there: o open, r refused, s silent, x it couldn't
{
    static int kept = -1;
    if (w.kind == 'a') { // one more cable was put in: its address here
        address(w.to, w.from, 24);
        up(w.to);
        return 'o';
    }
    sockaddr_storage from, to;
    const socklen_t a = place(from, w.from, w.own), b = place(to, w.to, w.port);
    const int family = from.ss_family;
    if (w.kind == 's')
        return write(kept, "x", 1) == 1 ? 'o' : 'x';
    const int fd = w.kind == 'p' ? socket(family, SOCK_RAW, family == AF_INET ? int(IPPROTO_ICMP) : int(IPPROTO_ICMPV6)) : socket(family, (w.kind == 'u' ? SOCK_DGRAM : SOCK_STREAM) | SOCK_NONBLOCK, 0);
    const int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof yes);
    if (fd < 0 || bind(fd, reinterpret_cast<sockaddr *>(&from), a) != 0)
        return close(fd), 'x';
    if (w.kind == 'l')
        return listen(fd, 8) == 0 ? 'o' : 'x'; // it stays open
    if (w.kind == 'u') {
        const char word[] = "hello";
        const bool sent = sendto(fd, word, 5, 0, reinterpret_cast<sockaddr *>(&to), b) == 5;
        close(fd);
        return sent ? 'o' : 'x';
    }
    if (w.kind == 'p') {
        uchar ask[16] = {uchar(family == AF_INET ? 8 : 128), 0, 0, 0, 0x12, 0x34, 0, 1};
        if (family == AF_INET) { // the kernel counts the sum only for the other kind
            quint32 sum = 0x0800 + 0x1234 + 1;
            sum = ~((sum & 0xffff) + (sum >> 16));
            ask[2] = uchar(sum >> 8);
            ask[3] = uchar(sum);
        }
        reinterpret_cast<sockaddr_in *>(&to)->sin_port = 0; // at the same place in both
        if (sendto(fd, ask, sizeof ask, 0, reinterpret_cast<sockaddr *>(&to), b) < 0)
            return close(fd), 'x';
        for (pollfd p{fd, POLLIN, 0}; poll(&p, 1, w.wait) > 0;) {
            uchar in[256];
            const ssize_t n = recv(fd, in, sizeof in, 0);
            const int at = family == AF_INET ? 20 : 0;
            if (n > at && in[at] == (family == AF_INET ? 0 : 129))
                return close(fd), 'o';
        }
        return close(fd), 's';
    }
    connect(fd, reinterpret_cast<sockaddr *>(&to), b);
    pollfd p{fd, POLLOUT, 0};
    const int n = poll(&p, 1, w.wait);
    int error = 0;
    socklen_t length = sizeof error;
    getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &length);
    if (n > 0 && !error) {
        close(kept);
        kept = fd;
        return 'o';
    }
    close(fd);
    return n == 0 ? 's' : 'r';
}

// Call it in main(), before there are threads. The other computer ends together with this program.
inline bool second(const char *own = "lab0")
{
    if (!trouble.isEmpty())
        return false;
    int ready[2], go[2];
    if (pipe2(ready, O_CLOEXEC) != 0 || pipe2(go, O_CLOEXEC) != 0 || pipe2(tell, O_CLOEXEC) != 0 || pipe2(hear, O_CLOEXEC) != 0)
        qFatal("no pipe");
    const pid_t child = fork();
    char sign = 0;
    if (child == 0) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        signal(SIGPIPE, SIG_IGN);
        if (unshare(CLONE_NEWNET) != 0 || write(ready[1], "1", 1) != 1 || read(go[0], &sign, 1) != 1 || sign != '1')
            _exit(1);
        put("/proc/sys/net/ipv6/conf/far0/accept_dad", "0");
        up("lo");
        address("far0", "192.168.88.1", 24);
        address("far0:1", "203.0.113.50", 32);
        up("far0");
        address("far0", "fd00:88::1", 64);
        address("far0", "2001:db8::50", 128);
        if (write(ready[1], "2", 1) != 1)
            _exit(1);
        for (Wish w; read(tell[0], &w, sizeof w) == ssize_t(sizeof w);)
            if (const char answer = carry(w); write(hear[1], &answer, 1) != 1)
                break;
        _exit(0);
    }
    if (child < 0 || read(ready[0], &sign, 1) != 1 || !cable(child, own, "far0")) {
        trouble = "no cable between two networks can be made here (veth)";
        return false;
    }
    there = child;
    put("/proc/sys/net/ipv6/conf/" + QByteArray(own) + "/accept_dad", "0");
    up("lo");
    address(own, "192.168.88.10", 24);
    up(own);
    address(own, "fd00:88::10", 64);
    if (write(go[1], "1", 1) != 1 || read(ready[0], &sign, 1) != 1 || sign != '2')
        qFatal("the second computer doesn't work");
    routes("192.168.88.1", "fd00:88::1", own);
    return true;
}
inline bool put(const QByteArray &path, const QByteArray &text) { return put(path.constData(), text); }

inline char wish(char kind, const char *from, const char *to, int port = 0, int wait = 200, int own = 0)
{
    Wish w;
    w.kind = kind;
    qstrncpy(w.from, from, sizeof w.from);
    qstrncpy(w.to, to, sizeof w.to);
    w.port = port;
    w.wait = wait;
    w.own = own;
    char answer = 'x';
    if (write(tell[1], &w, sizeof w) != ssize_t(sizeof w) || read(hear[0], &answer, 1) != 1)
        qFatal("the second computer is gone");
    return answer;
}

inline QList<int> waiting; // the kernel itself says yes to who connects, until this many wait
// A program here that waits on all addresses, of both kinds
// One more cable between the two, by its name here: 192.168.N.10 here, 192.168.N.1 there. Giving another name to one that is
// there would write to the log of the kernel, that is of the whole computer.
inline bool another(const char *own, int n)
{
    const QByteArray far = "far" + QByteArray::number(n), net = "192.168." + QByteArray::number(n);
    if (!cable(there, own, far.constData()))
        return false;
    address(own, (net + ".10").constData(), 24);
    up(own);
    return wish('a', (net + ".1").constData(), far.constData()) == 'o';
}

inline int door(int kind, int port, bool six = true)
{
    const int fd = socket(six ? AF_INET6 : AF_INET, kind | SOCK_CLOEXEC | SOCK_NONBLOCK, 0), yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    sockaddr_storage all;
    const socklen_t size = place(all, six ? "::" : "0.0.0.0", port);
    if (bind(fd, reinterpret_cast<sockaddr *>(&all), size) != 0 || (kind == SOCK_STREAM && listen(fd, 16) != 0))
        qFatal("port %d: %s", port, strerror(errno));
    if (kind == SOCK_STREAM)
        waiting << fd;
    return fd;
}

constexpr auto Home = "192.168.88.1", Home6 = "fd00:88::1", Away = "203.0.113.50", Away6 = "2001:db8::50", Here = "192.168.88.10", Here6 = "fd00:88::10";
inline char tcp(const char *from, int port)
{
    for (const int one : std::as_const(waiting))
        for (int fd; (fd = accept4(one, nullptr, nullptr, SOCK_CLOEXEC)) >= 0;)
            close(fd);
    return wish('t', from, strchr(from, ':') ? Here6 : Here, port);
}
inline char ping(const char *from) { return wish('p', from, strchr(from, ':') ? Here6 : Here); }
inline bool udp(int door, const char *from, int port, int own = 0, const char *to = nullptr) // did it arrive?
{
    char word[16];
    while (recv(door, word, sizeof word, 0) >= 0) { }
    if (wish('u', from, to ? to : strchr(from, ':') ? Here6 : Here, port, 0, own) != 'o')
        return false;
    pollfd p{door, POLLIN, 0};
    return poll(&p, 1, 150) > 0 && recv(door, word, sizeof word, 0) == 5;
}
}

#define NEEDS_NETWORK                                                                                                                                                                                                                                                      \
    if (!Lab::trouble.isEmpty())                                                                                                                                                                                                                                           \
        QSKIP(Lab::trouble.constData());                                                                                                                                                                                                                                   \
    QVERIFY(Lab::network() != Lab::outside);
#define NEEDS_MODULE(name)                                                                                                                                                                                                                                                 \
    if (!Lab::has(name))                                                                                                                                                                                                                                                   \
        QSKIP("needs the module " name ", and would make this kernel load it: run it in a virtual machine with WALDRICH_FIREWALL_MODULES=1");
