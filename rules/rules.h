// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// What the person chose, without Qt: the window, the service and the part that runs as root read and check it with this same code.
namespace Fire
{
inline constexpr char Table[] = "waldrich_firewall";
inline constexpr int LogGroup = 7119; // of NFLOG
inline constexpr size_t MostText = 64 * 1024, MostRules = 200, MostNetworks = 200;

struct Address { // a range; an address alone is the longest one
    std::array<uint8_t, 16> bytes{};
    bool six = false;
    int prefix = 0;
    static bool parse(const std::string &text, Address &out); // "192.168.1.20", "10.0.0.0/8", "fe80::/10"
    std::string text() const; // as it is written again: without the bits that don't count
    bool contains(const Address &other) const;
    bool local() const; // of a network that isn't the internet
    bool operator==(const Address &) const = default;
};

struct Span {
    bool udp = false;
    uint16_t first = 0, last = 0;
};
struct Service {
    const char *id;
    std::vector<Span> spans; // none is a ping
};
const std::vector<Service> &services();
const Service *service(const std::string &id);

struct Rule {
    enum From { Anywhere, Local, Only };
    bool out = false; // connections that this computer begins
    bool allow = true;
    bool home = true, away = false; // in which kind of network
    std::string service; // of the list, or else ports:
    bool tcp = false, udp = false;
    uint16_t first = 0, last = 0;
    From from = Local;
    Address only;
    bool operator==(const Rule &) const = default;

    std::vector<Span> spans() const;
    bool about(bool udp, uint16_t port) const;
};

struct Network {
    std::string id; // the UUID that NetworkManager gave to the connection
    bool home = false;
    bool operator==(const Network &) const = default;
};

struct Config {
    bool on = false;
    int64_t revision = 0; // counts what was confirmed
    int64_t owner = -1; // the user who confirmed it
    bool other = false; // networks that aren't known are home
    std::vector<Network> networks;
    bool homeOpen = false, awayOpen = false; // everything may come in that no rule blocks
    bool outOpen = true;
    bool inside = true; // containers and virtual machines of this computer reach it
    bool notices = false;
    std::vector<Rule> rules;
    bool operator==(const Config &) const = default;

    static Config usual(); // what one begins with
    static Config safe(); // when what was written can't be read
    static bool parse(const std::string &json, Config &out, std::string *why = nullptr); // all of it is right, or nothing
    std::string json() const;
    bool home(const std::string &network) const;
};

enum Reach { Nobody, Some, LocalOnes, Everybody };
Reach reach(const Config &config, bool home, bool udp, uint16_t port); // who gets to this port from the network
bool passes(const Config &config, bool home, bool udp, uint16_t port, const Address &from);

struct Link {
    std::string name; // of the interface
    std::string network;
};
bool nameable(const std::string &interface); // it can be written into a rule
bool inner(const std::string &interface); // a bridge of containers or virtual machines
std::string table(const Config &config, const std::vector<Link> &links); // as nft reads it; replaces the one before at once
std::string noTable();
}
