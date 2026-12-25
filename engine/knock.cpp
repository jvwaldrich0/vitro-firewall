// SPDX-License-Identifier: GPL-2.0-or-later
#include "knock.h"

#include <arpa/inet.h>
#include <cstring>
#include <linux/netfilter/nfnetlink.h>
#include <linux/netfilter/nfnetlink_log.h>
#include <linux/netlink.h>
#include <sys/socket.h>
#include <unistd.h>

bool readPacket(const uint8_t *p, size_t size, Knock &out)
{
    Knock k;
    size_t head = 0;
    uint8_t protocol = 0;
    if (size >= 20 && p[0] >> 4 == 4) {
        head = size_t(p[0] & 15) * 4;
        protocol = p[9];
        if (head < 20 || (p[6] & 0x1f) || p[7]) // a later piece has no ports
            return false;
        memcpy(k.from.bytes.data(), p + 12, 4);
        k.from.prefix = 32;
    } else if (size >= 40 && p[0] >> 4 == 6) {
        head = 40;
        protocol = p[6];
        for (int i = 0; i < 8 && (protocol == 0 || protocol == 43 || protocol == 60) && size >= head + 8; ++i) { // options
            protocol = p[head];
            head += 8 + size_t(p[head + 1]) * 8;
        }
        k.from.six = true;
        k.from.prefix = 128;
        memcpy(k.from.bytes.data(), p + 8, 16);
    }
    if (!head || size < head + 4 || (protocol != IPPROTO_TCP && protocol != IPPROTO_UDP))
        return false;
    k.udp = protocol == IPPROTO_UDP;
    k.port = uint16_t(p[head + 2] << 8 | p[head + 3]);
    out = k;
    return k.port != 0;
}

std::vector<Knock> readLog(const uint8_t *data, size_t size)
{
    std::vector<Knock> out;
    while (size >= sizeof(nlmsghdr)) {
        nlmsghdr m;
        memcpy(&m, data, sizeof m);
        if (m.nlmsg_len < sizeof m || m.nlmsg_len > size)
            break;
        if (m.nlmsg_type == (NFNL_SUBSYS_ULOG << 8 | NFULNL_MSG_PACKET) && m.nlmsg_len >= NLMSG_LENGTH(sizeof(nfgenmsg))) {
            size_t at = NLMSG_LENGTH(NLMSG_ALIGN(sizeof(nfgenmsg)));
            Knock knock;
            bool good = false;
            uint32_t link = 0;
            while (at + sizeof(nlattr) <= m.nlmsg_len) {
                nlattr a;
                memcpy(&a, data + at, sizeof a);
                if (a.nla_len < sizeof a || a.nla_len > m.nlmsg_len - at)
                    break;
                const uint8_t *value = data + at + sizeof a;
                const size_t length = a.nla_len - sizeof a;
                if ((a.nla_type & NLA_TYPE_MASK) == NFULA_PAYLOAD)
                    good = readPacket(value, length, knock);
                else if ((a.nla_type & NLA_TYPE_MASK) == NFULA_IFINDEX_INDEV && length == 4)
                    memcpy(&link, value, 4);
                at += NLA_ALIGN(a.nla_len);
            }
            knock.link = int(ntohl(link));
            if (good)
                out.push_back(knock);
        }
        const size_t step = NLMSG_ALIGN(size_t(m.nlmsg_len));
        if (step >= size)
            break;
        data += step;
        size -= step;
    }
    return out;
}

Log::Log()
{
    m_fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_NETFILTER);
    const auto say = [this](uint16_t type, const void *value, uint16_t length) {
        alignas(4) uint8_t m[64]{};
        nlmsghdr head{};
        head.nlmsg_type = NFNL_SUBSYS_ULOG << 8 | NFULNL_MSG_CONFIG;
        head.nlmsg_flags = NLM_F_REQUEST | NLM_F_ACK;
        nfgenmsg family{AF_UNSPEC, NFNETLINK_V0, htons(uint16_t(Fire::LogGroup))};
        nlattr a{uint16_t(sizeof(nlattr) + length), type};
        head.nlmsg_len = uint32_t(NLMSG_LENGTH(sizeof family) + NLA_ALIGN(a.nla_len));
        memcpy(m, &head, sizeof head);
        memcpy(m + NLMSG_HDRLEN, &family, sizeof family);
        memcpy(m + NLMSG_LENGTH(sizeof family), &a, sizeof a);
        memcpy(m + NLMSG_LENGTH(sizeof family) + sizeof a, value, length);
        uint8_t in[256];
        nlmsgerr answer{};
        if (send(m_fd, m, head.nlmsg_len, 0) != ssize_t(head.nlmsg_len))
            return false;
        // the kernel answers before send() returns
        const ssize_t n = recv(m_fd, in, sizeof in, 0);
        if (n < ssize_t(NLMSG_LENGTH(sizeof answer)))
            return false;
        memcpy(&answer, in + NLMSG_HDRLEN, sizeof answer);
        return answer.error == 0;
    };
    const nfulnl_msg_config_cmd bind{NFULNL_CFG_CMD_BIND};
    nfulnl_msg_config_mode mode{htonl(128), NFULNL_COPY_PACKET, 0};
    if (m_fd >= 0 && !(say(NFULA_CFG_CMD, &bind, sizeof bind) && say(NFULA_CFG_MODE, &mode, sizeof mode))) {
        close(m_fd);
        m_fd = -1;
    }
}

Log::~Log()
{
    if (m_fd >= 0)
        close(m_fd);
}

std::vector<Knock> Log::take()
{
    std::vector<Knock> out;
    alignas(8) static uint8_t in[1 << 16];
    for (int i = 0; i < 64 && out.size() < 256; ++i) {
        sockaddr_nl from{};
        socklen_t length = sizeof from;
        const ssize_t n = recvfrom(m_fd, in, sizeof in, 0, reinterpret_cast<sockaddr *>(&from), &length);
        if (n < 0 && (errno == ENOBUFS || errno == EINTR)) // too many at once
            continue;
        if (n <= 0)
            break;
        if (from.nl_pid != 0)
            continue;
        const auto some = readLog(in, size_t(n));
        out.insert(out.end(), some.begin(), some.end());
    }
    return out;
}
