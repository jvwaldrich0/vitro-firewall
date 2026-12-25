// SPDX-License-Identifier: GPL-2.0-or-later
#include "rules.h"

#include <algorithm>
#include <arpa/inet.h>
#include <cstring>
#include <jansson.h>
#include <memory>
#include <set>

using namespace Fire;

// ---- Addresses

bool Address::parse(const std::string &text, Address &out)
{
    const size_t slash = text.find('/');
    const std::string plain = text.substr(0, slash);
    Address a;
    if (text.size() > 64 || plain.find('\0') != plain.npos)
        return false;
    if (inet_pton(AF_INET, plain.c_str(), a.bytes.data()) != 1) {
        a.bytes = {};
        if (inet_pton(AF_INET6, plain.c_str(), a.bytes.data()) != 1)
            return false;
        a.six = true;
    }
    const int most = a.six ? 128 : 32;
    a.prefix = most;
    if (slash != text.npos) {
        const std::string number = text.substr(slash + 1);
        if (number.empty() || number.size() > 3 || number.find_first_not_of("0123456789") != number.npos)
            return false;
        a.prefix = std::stoi(number);
        if (a.prefix < 1 || a.prefix > most)
            return false;
    }
    for (int bit = a.prefix; bit < most; ++bit)
        a.bytes[size_t(bit / 8)] &= uint8_t(~(0x80 >> bit % 8));
    static const uint8_t mapped[12]{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    if (a.six && memcmp(a.bytes.data(), mapped, 12) == 0) // no packet of IPv6 has one of these
        return false;
    out = a;
    return true;
}

std::string Address::text() const
{
    char out[INET6_ADDRSTRLEN] = "";
    inet_ntop(six ? AF_INET6 : AF_INET, bytes.data(), out, sizeof out);
    return prefix == (six ? 128 : 32) ? out : std::string(out) + '/' + std::to_string(prefix);
}

bool Address::contains(const Address &other) const
{
    if (six != other.six || other.prefix < prefix)
        return false;
    for (int bit = 0; bit < prefix; ++bit)
        if ((bytes[size_t(bit / 8)] ^ other.bytes[size_t(bit / 8)]) & 0x80 >> bit % 8)
            return false;
    return true;
}

static const std::array<const char *, 4> Local4{"10.0.0.0/8", "169.254.0.0/16", "172.16.0.0/12", "192.168.0.0/16"};
static const std::array<const char *, 2> Local6{"fc00::/7", "fe80::/10"};

bool Address::local() const
{
    const auto within = [this](const char *text) {
        Address range;
        return parse(text, range) && range.contains(*this);
    };
    return six ? std::ranges::any_of(Local6, within) : std::ranges::any_of(Local4, within);
}

// ---- Services

const std::vector<Service> &Fire::services()
{
    static const std::vector<Service> all{
        {"kdeconnect", {{false, 1714, 1764}, {true, 1714, 1764}}},
        {"mdns", {{true, 5353, 5353}}},
        {"ping", {}},
        {"ssh", {{false, 22, 22}}},
        {"web", {{false, 80, 80}, {false, 443, 443}, {true, 443, 443}}},
        {"samba", {{false, 139, 139}, {false, 445, 445}, {true, 137, 138}}},
        {"nfs", {{false, 2049, 2049}}},
        {"printing", {{false, 631, 631}, {true, 631, 631}}},
        {"rdp", {{false, 3389, 3389}, {true, 3389, 3389}}},
        {"vnc", {{false, 5900, 5903}}},
        {"syncthing", {{false, 22000, 22000}, {true, 22000, 22000}, {true, 21027, 21027}}},
        {"localsend", {{false, 53317, 53317}, {true, 53317, 53317}}},
        {"steam", {{false, 27036, 27037}, {true, 27031, 27036}, {true, 10400, 10401}}},
        {"minecraft", {{false, 25565, 25565}, {true, 19132, 19133}}},
        {"jellyfin", {{false, 8096, 8096}, {false, 8920, 8920}, {true, 7359, 7359}}},
        {"torrent", {{false, 6881, 6889}, {true, 6881, 6889}}},
        {"wireguard", {{true, 51820, 51820}}},
    };
    return all;
}

const Service *Fire::service(const std::string &id)
{
    const auto it = std::ranges::find_if(services(), [&](const Service &s) { return id == s.id; });
    return it == services().end() ? nullptr : &*it;
}

std::vector<Span> Rule::spans() const
{
    if (const Service *known = Fire::service(service))
        return known->spans;
    std::vector<Span> out;
    if (tcp)
        out.push_back({false, first, last});
    if (udp)
        out.push_back({true, first, last});
    return out;
}

bool Rule::about(bool isUdp, uint16_t port) const
{
    return std::ranges::any_of(spans(), [&](const Span &s) { return s.udp == isUdp && port >= s.first && port <= s.last; });
}

// ---- Reading and writing

Config Config::usual()
{
    Config c;
    for (const char *id : {"kdeconnect", "mdns", "ping"}) {
        Rule rule;
        rule.service = id;
        c.rules.push_back(rule);
    }
    return c;
}

Config Config::safe()
{
    Config c;
    c.on = true;
    return c;
}

bool Config::home(const std::string &network) const
{
    const auto it = std::ranges::find(networks, network, &Network::id);
    return network.empty() || it == networks.end() ? other : it->home;
}

namespace
{
using Json = std::unique_ptr<json_t, decltype(&json_decref)>;

// Reads each member once, of the right type; what is missing or not known is wrong
class Members
{
public:
    explicit Members(const json_t *object) : m_object(object), m_good(json_is_object(object)) {}
    void flag(const char *name, bool &out)
    {
        const json_t *value = get(name);
        if ((m_good = m_good && json_is_boolean(value)))
            out = json_is_true(value);
    }
    void number(const char *name, int64_t &out, int64_t least, int64_t most)
    {
        const json_t *value = get(name);
        if ((m_good = m_good && json_is_integer(value) && json_integer_value(value) >= least && json_integer_value(value) <= most))
            out = json_integer_value(value);
    }
    void text(const char *name, std::string &out, size_t most)
    {
        const json_t *value = get(name);
        if ((m_good = m_good && json_is_string(value) && json_string_length(value) <= most))
            out.assign(json_string_value(value), json_string_length(value));
    }
    const json_t *list(const char *name, size_t most)
    {
        const json_t *value = get(name);
        m_good = m_good && json_is_array(value) && json_array_size(value) <= most;
        return m_good ? value : nullptr;
    }
    bool done() const { return m_good && json_object_size(m_object) == m_read; }

private:
    const json_t *get(const char *name)
    {
        ++m_read;
        return m_good ? json_object_get(m_object, name) : nullptr;
    }
    const json_t *m_object;
    size_t m_read = 0;
    bool m_good;
};

bool uuid(const std::string &text)
{
    if (text.size() != 36)
        return false;
    for (size_t i = 0; i < text.size(); ++i)
        if (i == 8 || i == 13 || i == 18 || i == 23 ? text[i] != '-' : !strchr("0123456789abcdef", text[i]))
            return false;
    return true;
}

bool read(const json_t *from, Rule &rule)
{
    Members m(from);
    int64_t first = 0, last = 0;
    std::string who;
    m.flag("out", rule.out);
    m.flag("allow", rule.allow);
    m.flag("home", rule.home);
    m.flag("away", rule.away);
    m.text("service", rule.service, 32);
    m.flag("tcp", rule.tcp);
    m.flag("udp", rule.udp);
    m.number("first", first, 0, 65535);
    m.number("last", last, 0, 65535);
    m.text("from", who, 64);
    if (!m.done() || (!rule.home && !rule.away))
        return false;
    rule.first = uint16_t(first);
    rule.last = uint16_t(last);
    if (rule.service.empty() ? !(rule.tcp || rule.udp) || first < 1 || last < first : !Fire::service(rule.service) || rule.tcp || rule.udp || first || last)
        return false;
    rule.from = who == "any" ? Rule::Anywhere : who == "local" ? Rule::Local : Rule::Only;
    return rule.from != Rule::Only || Address::parse(who, rule.only);
}
}

bool Config::parse(const std::string &json, Config &out, std::string *why)
{
    const auto wrong = [why](const char *what) {
        if (why)
            *why = what;
        return false;
    };
    if (json.size() > MostText)
        return wrong("size");
    json_error_t error;
    const Json root(json_loadb(json.data(), json.size(), JSON_REJECT_DUPLICATES, &error), json_decref);
    if (!root)
        return wrong("json");
    Config c;
    int64_t version = 0;
    Members m(root.get());
    m.number("version", version, 1, 1);
    m.flag("on", c.on);
    m.number("revision", c.revision, 0, int64_t(1) << 50);
    m.number("owner", c.owner, -1, 0xfffffffe);
    m.flag("other", c.other);
    m.flag("homeOpen", c.homeOpen);
    m.flag("awayOpen", c.awayOpen);
    m.flag("outOpen", c.outOpen);
    m.flag("inside", c.inside);
    m.flag("notices", c.notices);
    const json_t *networks = m.list("networks", MostNetworks), *rules = m.list("rules", MostRules);
    if (!m.done())
        return wrong("members");
    size_t i;
    const json_t *one;
    std::set<std::string> seen;
    json_array_foreach(networks, i, one) {
        Network network;
        Members n(one);
        n.text("id", network.id, 36);
        n.flag("home", network.home);
        if (!n.done() || !uuid(network.id) || !seen.insert(network.id).second)
            return wrong("network");
        c.networks.push_back(network);
    }
    json_array_foreach(rules, i, one) {
        Rule rule;
        if (!read(one, rule))
            return wrong("rule");
        c.rules.push_back(rule);
    }
    out = c;
    return true;
}

std::string Config::json() const
{
    const Json root(json_object(), json_decref);
    const auto flag = [](json_t *to, const char *name, bool value) { json_object_set_new(to, name, json_boolean(value)); };
    json_t *o = root.get(), *nets = json_array(), *list = json_array();
    json_object_set_new(o, "version", json_integer(1));
    flag(o, "on", on);
    json_object_set_new(o, "revision", json_integer(revision));
    json_object_set_new(o, "owner", json_integer(owner));
    flag(o, "other", other);
    flag(o, "homeOpen", homeOpen);
    flag(o, "awayOpen", awayOpen);
    flag(o, "outOpen", outOpen);
    flag(o, "inside", inside);
    flag(o, "notices", notices);
    for (const Network &network : networks) {
        json_t *one = json_object();
        json_object_set_new(one, "id", json_string(network.id.c_str()));
        flag(one, "home", network.home);
        json_array_append_new(nets, one);
    }
    for (const Rule &rule : rules) {
        json_t *one = json_object();
        flag(one, "out", rule.out);
        flag(one, "allow", rule.allow);
        flag(one, "home", rule.home);
        flag(one, "away", rule.away);
        json_object_set_new(one, "service", json_string(rule.service.c_str()));
        flag(one, "tcp", rule.tcp);
        flag(one, "udp", rule.udp);
        json_object_set_new(one, "first", json_integer(rule.first));
        json_object_set_new(one, "last", json_integer(rule.last));
        json_object_set_new(one, "from", json_string(rule.from == Rule::Anywhere ? "any" : rule.from == Rule::Local ? "local" : rule.only.text().c_str()));
        json_array_append_new(list, one);
    }
    json_object_set_new(o, "networks", nets);
    json_object_set_new(o, "rules", list);
    const std::unique_ptr<char, decltype(&free)> text(json_dumps(o, JSON_INDENT(1)), free);
    return text ? text.get() : "";
}

// ---- What a port is open to

// Blocking comes first, whatever the order is: see table()
template<typename Matches> static bool decide(const Config &config, bool home, bool udp, uint16_t port, Matches matches)
{
    bool allowed = home ? config.homeOpen : config.awayOpen;
    for (const Rule &rule : config.rules) {
        if (rule.out || !(home ? rule.home : rule.away) || !rule.about(udp, port) || !matches(rule))
            continue;
        if (!rule.allow)
            return false;
        allowed = true;
    }
    return allowed;
}

bool Fire::passes(const Config &config, bool home, bool udp, uint16_t port, const Address &from)
{
    return decide(config, home, udp, port, [&](const Rule &rule) { return rule.from == Rule::Anywhere || (rule.from == Rule::Local ? from.local() : rule.only.contains(from)); });
}

Reach Fire::reach(const Config &config, bool home, bool udp, uint16_t port)
{
    if (decide(config, home, udp, port, [](const Rule &rule) { return rule.from == Rule::Anywhere; }))
        return decide(config, home, udp, port, [](const Rule &rule) { return rule.from != Rule::Only; }) ? Everybody : Some;
    if (decide(config, home, udp, port, [](const Rule &rule) { return rule.from != Rule::Only; }))
        return LocalOnes;
    const bool some = std::ranges::any_of(config.rules, [&](const Rule &rule) { return !rule.out && rule.allow && rule.from == Rule::Only && (home ? rule.home : rule.away) && rule.about(udp, port) && passes(config, home, udp, port, rule.only); });
    return some ? Some : Nobody;
}

// ---- The table of nftables

bool Fire::nameable(const std::string &interface)
{
    return !interface.empty() && interface.size() < 16 && interface.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") == interface.npos;
}

namespace
{
template<typename List> std::string joined(const List &list, const char *before = "", const char *after = "")
{
    std::string out;
    for (const auto &one : list)
        out += (out.empty() ? "" : ", ") + (before + std::string(one) + after);
    return out;
}

// The bridges of Docker, Podman, libvirt, LXC and Incus. Docker calls its own "br-" and twelve hexadecimal digits: two of them
// are asked for, so that a bridge of the person with a network card in it (br-lan, br-eth0) isn't taken for one.
const std::vector<std::string> &bridges()
{
    static const std::vector<std::string> all = [] {
        std::vector<std::string> names{"docker0", "docker_gwbridge", "podman*", "cni-podman*", "virbr*", "lxcbr*", "lxdbr*", "incusbr*"};
        for (const char a : std::string("0123456789abcdef"))
            for (const char b : std::string("0123456789abcdef"))
                names.push_back(std::string("br-") + a + b + '*');
        return names;
    }();
    return all;
}

void write(std::string &out, const Rule &rule)
{
    const std::string side = rule.out ? "daddr" : "saddr", then = rule.allow ? " accept" : rule.out ? " goto refused" : " drop";
    std::vector<std::string> who;
    if (rule.from == Rule::Anywhere)
        who = {""};
    else if (rule.from == Rule::Local)
        who = {"ip " + side + " @local4 ", "ip6 " + side + " @local6 "};
    else
        who = {(rule.only.six ? "ip6 " : "ip ") + side + ' ' + rule.only.text() + ' '};
    std::vector<std::string> what;
    for (const bool udp : {false, true}) {
        std::vector<std::string> ports;
        for (const Span &span : rule.spans())
            if (span.udp == udp)
                ports.push_back(std::to_string(span.first) + (span.last != span.first ? '-' + std::to_string(span.last) : ""));
        if (!ports.empty())
            what.push_back(std::string(udp ? "udp" : "tcp") + " dport { " + joined(ports) + " }");
    }
    if (what.empty())
        what = {"icmp type echo-request", "icmpv6 type echo-request"};
    for (const std::string &from : who)
        for (const std::string &one : what)
            if (!(one[0] == 'i' && !from.empty() && (one.starts_with("icmpv6")) != from.starts_with("ip6"))) // a ping of one kind from the other
                out += "\t\t" + from + one + then + '\n';
}

void chain(std::string &out, const Config &config, bool away, bool outgoing)
{
    out += std::string("\tchain ") + (outgoing ? "out_" : "in_") + (away ? "public" : "home") + " {\n";
    for (const bool allow : {false, true})
        for (const Rule &rule : config.rules)
            if (rule.out == outgoing && rule.allow == allow && (away ? rule.away : rule.home))
                write(out, rule);
    if (outgoing) {
        if (!config.outOpen) { // KDE Connect looks for the others itself
            for (const Rule &rule : config.rules)
                if (!rule.out && rule.allow && rule.service == "kdeconnect" && (away ? rule.away : rule.home))
                    out += "\t\tip daddr { 255.255.255.255, 10.0.0.0/8, 172.16.0.0/12, 192.168.0.0/16 } meta l4proto { tcp, udp } th dport 1714-1764 accept\n";
            out += "\t\tgoto refused\n";
        }
    } else {
        out += away ? (config.awayOpen ? "\t\taccept\n" : "\t\tgoto blocked\n") : config.homeOpen ? "\t\taccept\n" : "\t\tgoto blocked\n";
    }
    out += "\t}\n";
}
}

bool Fire::inner(const std::string &interface)
{
    return std::ranges::any_of(bridges(), [&](const std::string &name) { return name.back() == '*' ? interface.starts_with(name.substr(0, name.size() - 1)) : interface == name; });
}

std::string Fire::noTable()
{
    const std::string name = std::string("table inet ") + Table;
    return name + "\ndelete " + name + '\n'; // the first makes it when it isn't there, or the second would fail
}

std::string Fire::table(const Config &config, const std::vector<Link> &links)
{
    std::vector<std::string> home, away;
    for (const Link &link : links)
        if (nameable(link.name))
            (config.home(link.network) ? home : away).push_back(link.name);
    const bool outgoing = !config.outOpen || std::ranges::any_of(config.rules, &Rule::out);
    const auto turn = [&](const char *way, const char *chain) { // each interface to the rules of its network
        std::string out;
        const auto &odd = config.other ? away : home;
        if (!odd.empty())
            out = std::string("\t\t") + way + " { " + joined(odd, "\"", "\"") + " } goto " + chain + (config.other ? "public\n" : "home\n");
        return out + "\t\tgoto " + chain + (config.other ? "home\n" : "public\n");
    };
    std::string out = noTable() + "table inet " + Table + " {\n"
        "\tset local4 {\n\t\ttype ipv4_addr\n\t\tflags interval\n\t\telements = { " + joined(Local4) + " }\n\t}\n"
        "\tset local6 {\n\t\ttype ipv6_addr\n\t\tflags interval\n\t\telements = { " + joined(Local6) + " }\n\t}\n"
        "\tset bridges {\n\t\ttype ifname\n\t\tflags interval\n\t\telements = { " + joined(bridges(), "\"", "\"") + " }\n\t}\n"
        "\tchain input {\n\t\ttype filter hook input priority filter; policy drop;\n"
        "\t\tiifname \"lo\" accept\n"
        "\t\tct state established,related accept\n"
        // what the network itself needs: errors, neighbours, routers and groups
        "\t\ticmp type { destination-unreachable, time-exceeded, parameter-problem } accept\n"
        "\t\ticmpv6 type { destination-unreachable, packet-too-big, time-exceeded, parameter-problem, mld-listener-query, mld-listener-report, mld-listener-done, nd-router-solicit, nd-router-advert, nd-neighbor-solicit, nd-neighbor-advert, mld2-listener-report } accept\n"
        "\t\tmeta l4proto 2 accept\n"
        "\t\tmeta nfproto ipv4 udp sport 67 udp dport 68 accept\n"
        "\t\tip6 saddr fe80::/10 udp sport 547 udp dport 546 accept\n"
        "\t\tct state invalid drop\n"
        "\t\tiifname @bridges " + (config.inside ? "accept\n" : "meta l4proto { tcp, udp } th dport { 53, 67, 547 } accept\n")
        + turn("iifname", "in_") + "\t}\n";
    // it needs modules of the kernel that nothing else here does
    out += std::string("\tchain blocked {\n") + (config.notices ? "\t\tmeta pkttype host limit rate 10/second burst 30 packets log group " + std::to_string(LogGroup) + " snaplen 128\n" : "") + "\t\tdrop\n\t}\n";
    if (outgoing) {
        out += std::string("\tchain output {\n\t\ttype filter hook output priority filter; policy accept;\n"
            "\t\toifname \"lo\" accept\n"
            "\t\tct state established,related accept\n")
            + (config.outOpen ? "" : "\t\tmeta l4proto { 1, 2, 58 } accept\n\t\tmeta l4proto { tcp, udp } th dport { 53, 853 } accept\n\t\tudp dport { 67, 123, 547, 5353 } accept\n\t\toifname @bridges accept\n")
            + turn("oifname", "out_") + "\t}\n"
            "\tchain refused {\n\t\tmeta l4proto tcp reject with tcp reset\n\t\treject\n\t}\n"; // a program is told at once
    }
    std::string rest;
    for (const bool to : {false, true})
        for (const bool which : {false, true})
            if (!which || outgoing)
                chain(rest, config, to, which);
    return out + rest + "}\n";
}
