// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <string>
#include <vector>

// The packet filter of the kernel, through libnftables. It only gets text that this program wrote itself.
namespace Nft
{
bool run(const std::string &text, std::string *trouble = nullptr); // all of it at once, or nothing
std::string ours(); // our table as the kernel has it now, or nothing

struct Other { // another table that also decides what comes in
    std::string name;
    bool drops = false; // what it doesn't know is dropped
};
struct Ports {
    bool udp = false;
    int first = 0, last = 0; // 0: there are some, but they can't be told
};
struct Rest {
    std::vector<Other> others;
    std::vector<Ports> forwarded; // to containers and virtual machines, before our rules see them
};
Rest rest(); // of what isn't ours: it is only read
Rest read(const std::string &json);
}
