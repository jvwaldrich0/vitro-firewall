// SPDX-License-Identifier: GPL-3.0-or-later
#include "kernel.h"

#include <algorithm>
#include <arpa/inet.h>
#include <cstring>

Ip Ip::read(const void *bytes, bool six)
{
    static const uchar mapped[12]{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    const auto *from = static_cast<const uchar *>(bytes);
    Ip ip;
    if (six && memcmp(from, mapped, 12) == 0) {
        six = false;
        from += 12;
    }
    ip.six = six;
    memcpy(ip.bytes.data(), from, six ? 16 : 4);
    return ip;
}

bool Ip::any() const { return std::ranges::all_of(bytes, [](uchar b) { return !b; }); }
bool Ip::loopback() const { return six ? !any() && bytes[15] == 1 && std::all_of(bytes.begin(), bytes.begin() + 15, [](uchar b) { return !b; }) : bytes[0] == 127; }
bool Ip::group() const { return six ? bytes[0] == 0xff : bytes[0] >= 224; }
bool Ip::linkLocal() const { return six ? bytes[0] == 0xfe && (bytes[1] & 0xc0) == 0x80 : bytes[0] == 169 && bytes[1] == 254; }

QString Ip::text() const
{
    char out[INET6_ADDRSTRLEN] = "";
    inet_ntop(six ? AF_INET6 : AF_INET, bytes.data(), out, sizeof out);
    return QString::fromLatin1(out);
}
