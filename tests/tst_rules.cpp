// SPDX-License-Identifier: GPL-3.0-or-later
// What is read, what is refused, and what it says about a port. Nothing is loaded here.
#include "knock.h"
#include "nft.h"
#include "rules.h"

#include <QRandomGenerator>
#include <QTest>

using namespace Fire;

static Rule ports(int first, int last, Rule::From from = Rule::Local, bool allow = true, bool udp = false)
{
    Rule r;
    r.tcp = !udp;
    r.udp = udp;
    r.first = uint16_t(first);
    r.last = uint16_t(last);
    r.from = from;
    r.allow = allow;
    return r;
}
static Address ip(const char *text)
{
    Address a;
    if (!Address::parse(text, a))
        qFatal("%s", text);
    return a;
}
static std::string swap(std::string text, const std::string &what, const std::string &by)
{
    const auto at = text.find(what);
    if (at == text.npos)
        qFatal("no %s", what.c_str());
    return text.replace(at, what.size(), by);
}

class TestRules : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void addresses_data()
    {
        QTest::addColumn<QByteArray>("in");
        QTest::addColumn<QByteArray>("out"); // nothing: refused
        for (const auto &[in, out] : std::initializer_list<std::pair<const char *, const char *>>{{"192.168.1.20", "192.168.1.20"}, {"192.168.1.20/24", "192.168.1.0/24"}, {"10.1.2.3/8", "10.0.0.0/8"}, {"192.168.1.20/32", "192.168.1.20"}, {"2001:DB8::1/33", "2001:db8::/33"}, {"fe80::1", "fe80::1"}, {"::1/128", "::1"},
                 {"", ""}, {"/8", ""}, {"10.0.0.0/", ""}, {"10.0.0.0/0", ""}, {"::/0", ""}, {"10.0.0.0/33", ""}, {"fe80::/129", ""}, {"10.0.0.0/08x", ""}, {"10.0.0.0/-1", ""}, {"10.0.0.0/8/8", ""}, {"010.0.0.1", ""}, {"10.0.0", ""}, {" 10.0.0.1", ""}, {"10.0.0.1 accept", ""}, {"::ffff:10.0.0.1", ""}, {"fe80::1%eth0", ""}, {"host.example", ""}, {"1.2.3.4;flush ruleset", ""}})
            QTest::newRow(*in ? in : "nothing") << QByteArray(in) << QByteArray(out);
    }
    void addresses()
    {
        QFETCH(QByteArray, in);
        QFETCH(QByteArray, out);
        Address a;
        QCOMPARE(Address::parse(in.toStdString(), a), !out.isEmpty());
        if (!out.isEmpty()) {
            QCOMPARE(a.text(), out.toStdString());
            Address again;
            QVERIFY(Address::parse(a.text(), again) && again == a);
        }
        QVERIFY(!Address::parse(std::string("10.0.0.1\0 ", 10), a));
    }
    void local()
    {
        for (const char *text : {"10.9.8.7", "172.16.0.1", "172.31.255.255", "192.168.88.1", "169.254.1.1", "fe80::1", "fd00:88::1"})
            QVERIFY2(ip(text).local(), text);
        for (const char *text : {"172.32.0.1", "11.0.0.1", "192.169.0.1", "203.0.113.50", "2001:db8::50", "8.0.0.0/5"})
            QVERIFY2(!ip(text).local(), text);
    }

    void roundTrip()
    {
        Config c = Config::usual();
        c.on = c.homeOpen = c.notices = true;
        c.outOpen = c.inside = false;
        c.revision = 41;
        c.owner = 1000;
        c.networks = {{"01234567-89ab-cdef-0123-456789abcdef", true}};
        c.rules.push_back(ports(1, 65535, Rule::Anywhere));
        c.rules.push_back(ports(22, 22, Rule::Only, false));
        c.rules.back().only = ip("2001:db8::/32");
        for (const Service &s : services()) {
            Rule r;
            r.service = s.id;
            r.out = true;
            c.rules.push_back(r);
        }
        Config back;
        std::string why;
        QVERIFY2(Config::parse(c.json(), back, &why), why.c_str());
        QVERIFY(back == c);
        QCOMPARE(back.json(), c.json());
        QVERIFY(c.home("01234567-89ab-cdef-0123-456789abcdef"));
        QVERIFY(!c.home("") && !c.home("other"));
    }

    void refused_data()
    {
        QTest::addColumn<QByteArray>("text");
        Config c = Config::usual();
        c.rules = {ports(22, 80)};
        c.networks = {{"01234567-89ab-cdef-0123-456789abcdef", true}};
        const std::string good = c.json();
        Config out;
        QVERIFY(Config::parse(good, out));
        const auto add = [](const char *name, const std::string &text) { QTest::newRow(name) << QByteArray::fromStdString(text); };
        add("nothing", "");
        add("no json", "on: true");
        add("a list", "[]");
        add("cut", good.substr(0, good.size() / 2));
        add("more after it", good + "{}");
        add("another version", swap(good, "\"version\": 1", "\"version\": 2"));
        add("a member too many", swap(good, "\"on\":", "\"include\": \"/etc/shadow\", \"on\":"));
        add("a member missing", swap(good, "\"on\": false,", ""));
        add("a member twice", swap(good, "\"on\": false,", "\"on\": false, \"on\": true,"));
        add("text for a flag", swap(good, "\"on\": false", "\"on\": \"false\""));
        add("a number for a flag", swap(good, "\"on\": false", "\"on\": 0"));
        add("port 0", swap(good, "\"first\": 22", "\"first\": 0"));
        add("port 65536", swap(good, "\"last\": 80", "\"last\": 65536"));
        add("a negative port", swap(good, "\"first\": 22", "\"first\": -22"));
        add("a very large port", swap(good, "\"last\": 80", "\"last\": 18446744073709551616"));
        add("backwards", swap(good, "\"last\": 80", "\"last\": 21"));
        add("a broken port", swap(good, "\"first\": 22", "\"first\": 22.5"));
        add("a port as text", swap(good, "\"first\": 22", "\"first\": \"22\""));
        add("no protocol", swap(good, "\"tcp\": true", "\"tcp\": false"));
        add("a service that isn't there", swap(good, "\"service\": \"\"", "\"service\": \"x; flush ruleset\""));
        add("a service and ports", swap(good, "\"service\": \"\"", "\"service\": \"ssh\""));
        add("from words", swap(good, "\"from\": \"local\"", "\"from\": \"0.0.0.0/0 accept; flush ruleset; #\""));
        add("from a list of nothing", swap(good, "\"from\": \"local\"", "\"from\": \"\""));
        add("in no network", swap(good, "\"home\": true,\n   \"away\": false", "\"home\": false,\n   \"away\": false"));
        add("a network that isn't one", swap(good, "01234567-89ab-cdef-0123-456789abcdef", "../../../../../../../etc/shadow-12345"));
        add("a network with big letters", swap(good, "01234567-89ab", "01234567-89AB"));
        add("text with a zero", swap(good, "\"from\": \"local\"", "\"from\": \"local\\u0000x\""));
        c.networks.push_back(c.networks[0]);
        add("a network twice", c.json());
        c.networks.clear();
        c.rules.assign(MostRules + 1, ports(1, 2));
        add("too many rules", c.json());
        add("too much text", good + std::string(MostText + 1 - good.size(), ' '));
        add("an unknown service", swap(Config::usual().json(), "\"service\": \"mdns\"", "\"service\": \"telnet\""));
        add("deep", std::string(30000, '['));
        c.rules.clear();
        c.revision = -1;
        add("a revision before the first", c.json());
    }
    void refused()
    {
        QFETCH(QByteArray, text);
        Config c = Config::usual();
        const Config before = c;
        std::string why;
        QVERIFY(!Config::parse(text.toStdString(), c, &why));
        QVERIFY(!why.empty());
        QVERIFY(c == before); // nothing of it stays
    }

    // Bytes that aren't right anywhere never make a text with something of them in it
    void garbage()
    {
        QRandomGenerator random(5);
        const std::string good = Config::usual().json();
        int read = 0;
        for (int i = 0; i < 20000; ++i) {
            std::string text = good;
            for (int n = random.bounded(1, 5); n; --n)
                text[size_t(random.bounded(int(text.size())))] = char(random.bounded(256));
            Config c;
            if (Config::parse(text, c)) {
                ++read;
                const std::string out = table(c, {});
                QVERIFY(out.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 =_-,.:;@/*{}\"\n\t") == out.npos);
            }
        }
        QVERIFY(read < 20000);
    }

    void interfaces()
    {
        for (const char *good : {"eth0", "wlp0s20f3", "enx001122334455", "tun-work", "vlan.10", "a_b"})
            QVERIFY(nameable(good));
        for (const char *bad : {"", "eth0\" accept", "a*", "sixteen-letters-", "eth 0", "é", "eth0;", "a\nb"})
            QVERIFY2(!nameable(bad), bad);
        Config c = Config::usual();
        c.networks = {{"01234567-89ab-cdef-0123-456789abcdef", true}};
        const std::string text = table(c, {{"eth0\" accept #", "01234567-89ab-cdef-0123-456789abcdef"}, {"eth1", "01234567-89ab-cdef-0123-456789abcdef"}, {"eth2", "x"}});
        QVERIFY(text.find('#') == text.npos);
        QVERIFY(text.find("iifname { \"eth1\" } goto in_home") != text.npos);
        QVERIFY(text.find("eth2") == text.npos); // it gets what the others get
        c.other = true;
        QVERIFY(table(c, {{"eth2", ""}}).find("in_public\n") == table(c, {}).find("in_public\n"));
    }

    void onlyOurs() // no word of it is about anything but our table
    {
        const std::string text = table(Config::usual(), {});
        QVERIFY(text.find("flush") == text.npos && text.find("include") == text.npos);
        for (size_t at = text.find("table "); at != text.npos; at = text.find("table ", at + 1))
            QCOMPARE(text.substr(at, 28), std::string("table inet waldrich_firewall"));
        QVERIFY(text.find("hook input priority filter; policy drop;") != text.npos);
        QVERIFY(text.find("hook forward") == text.npos && text.find("hook prerouting") == text.npos); // containers go on
        QVERIFY(text.find("log") == text.npos);
        Config told = Config::usual();
        told.notices = true;
        QVERIFY(table(told, {}).find("limit rate 10/second burst 30 packets log group 7119") != std::string::npos); // nobody fills anything
        told.outOpen = false;
        QVERIFY(table(told, {}).find("th dport 1714-1764 accept") != std::string::npos); // KDE Connect calls the others itself
    }

    void reaching()
    {
        Config c;
        c.on = true;
        QCOMPARE(reach(c, true, false, 22), Nobody);
        c.rules = {ports(20, 30)};
        QCOMPARE(reach(c, true, false, 22), LocalOnes);
        QCOMPARE(reach(c, true, true, 22), Nobody); // UDP
        QCOMPARE(reach(c, false, false, 22), Nobody); // elsewhere
        QCOMPARE(reach(c, true, false, 31), Nobody);
        c.rules.push_back(ports(22, 22, Rule::Anywhere));
        QCOMPARE(reach(c, true, false, 22), Everybody);
        c.rules.push_back(ports(22, 22, Rule::Local, false)); // blocking wins, and only from there
        QCOMPARE(reach(c, true, false, 22), Some);
        QVERIFY(!passes(c, true, false, 22, ip("192.168.1.1")) && passes(c, true, false, 22, ip("203.0.113.1")));
        c.rules.push_back(ports(22, 22, Rule::Anywhere, false));
        QCOMPARE(reach(c, true, false, 22), Nobody);
        c.rules = {ports(22, 22, Rule::Only)};
        c.rules[0].only = ip("192.168.1.0/24");
        QCOMPARE(reach(c, true, false, 22), Some);
        QVERIFY(passes(c, true, false, 22, ip("192.168.1.7")) && !passes(c, true, false, 22, ip("192.168.2.7")));
        c.homeOpen = true;
        QCOMPARE(reach(c, true, false, 9), Everybody);
        QCOMPARE(reach(Config::usual(), true, true, 1716), LocalOnes);
        QCOMPARE(reach(Config::usual(), true, false, 1764), LocalOnes);
        QCOMPARE(reach(Config::usual(), false, false, 1716), Nobody);
        QCOMPARE(reach(Config::safe(), true, false, 1716), Nobody);
    }

    void others() // what nft -j says about tables that aren't ours
    {
        const auto chain = [](const char *family, const char *table, const char *name, const char *rest) { return std::string("{\"chain\":{\"family\":\"") + family + "\",\"table\":\"" + table + "\",\"name\":\"" + name + "\"" + rest + "}}"; };
        const char drop[] = ",\"type\":\"filter\",\"hook\":\"input\",\"prio\":0,\"policy\":\"drop\"", accept[] = ",\"type\":\"filter\",\"hook\":\"input\",\"prio\":10,\"policy\":\"accept\"", forward[] = ",\"type\":\"filter\",\"hook\":\"forward\",\"prio\":0,\"policy\":\"drop\"";
        const auto rest = [](const std::string &inside) { return Nft::read("{\"nftables\":[{\"metainfo\":{}}," + inside + "]}"); };
        QCOMPARE(rest(chain("ip", "filter", "FORWARD", forward) + "," + chain("ip", "filter", "INPUT", accept)).others.size(), 0u); // as Docker leaves it
        QCOMPARE(rest(chain("inet", "waldrich_firewall", "input", drop)).others.size(), 0u);
        QCOMPARE(rest(chain("ip", "filter", "INPUT", drop)).others.at(0).name, std::string("ip filter"));
        QCOMPARE(rest(chain("inet", "firewalld", "filter_INPUT", accept)).others.at(0).name, std::string("firewalld"));
        QCOMPARE(rest(chain("ip", "filter", "ufw-before-input", "") + "," + chain("ip6", "filter", "ufw6-before-input", "")).others.size(), 1u);
        const auto rule = [](const char *table, const char *match, const char *target) { return std::string("{\"rule\":{\"family\":\"ip\",\"table\":\"") + table + "\",\"chain\":\"c\",\"expr\":[{\"match\":{\"op\":\"==\",\"left\":{\"payload\":{\"protocol\":\"tcp\",\"field\":\"dport\"}},\"right\":" + match + "}}," + target + "]}}"; };
        const auto xt = rest(rule("nat", "8080", "{\"xt\":{\"type\":\"target\",\"name\":\"DNAT\"}}") + "," + rule("nat", "9", "{\"accept\":null}"));
        QCOMPARE(xt.forwarded.size(), 1u);
        QVERIFY(!xt.forwarded[0].udp && xt.forwarded[0].first == 8080 && xt.forwarded[0].last == 8080);
        const auto own = rest(rule("x", "{\"set\":[80,{\"range\":[90,99]}]}", "{\"dnat\":{\"addr\":\"10.0.0.1\"}}"));
        QCOMPARE(own.forwarded.size(), 2u);
        QCOMPARE(own.forwarded[1].last, 99);
        QCOMPARE(rest(rule("x", "\"@map\"", "{\"dnat\":{}}")).forwarded.at(0).first, 0); // there is something, not said what
        for (const char *odd : {"", "{}", "[]", "{\"nftables\":{}}", "{\"nftables\":[1,null,{\"rule\":5},{\"chain\":[]},{\"rule\":{\"expr\":[{\"match\":{\"left\":[]}}]}}]}"})
            QCOMPARE(Nft::read(odd).others.size() + Nft::read(odd).forwarded.size(), 0u);
    }

    void packets() // what the kernel hands over is written by strangers
    {
        const QByteArray four = QByteArray::fromHex("4500003c1c4640004006b1e6c0a85801c0a8580a") + QByteArray::fromHex("d431001600000000000000005002200000000000");
        Knock k;
        const auto read = [&k](const QByteArray &p) { return readPacket(reinterpret_cast<const uint8_t *>(p.constData()), size_t(p.size()), k); };
        QVERIFY(read(four) && !k.udp && k.port == 22 && k.from == ip("192.168.88.1"));
        QByteArray options = four;
        options[0] = 0x4f; // longer than it is
        QVERIFY(!read(options));
        QByteArray later = four;
        later[7] = 1;
        QVERIFY(!read(later));
        const QByteArray six = QByteArray::fromHex("6000000000101140") + QByteArray::fromHex("fd000088000000000000000000000001") + QByteArray(16, '\0') + QByteArray::fromHex("1000003500080000");
        QVERIFY(read(six) && k.udp && k.port == 53 && k.from == ip("fd00:88::1"));
        for (qsizetype i = 0; i < four.size(); ++i)
            QVERIFY(!read(four.first(i)) || i >= 24);
        // a message with one packet, and the same one when it says that the packet is longer than the message
        QByteArray message = QByteArray::fromHex("400000000004000000000000000000000000000000") .first(20) + QByteArray::fromHex("2c000900") + four;
        message[0] = char(message.size());
        const auto log = [&message] { return readLog(reinterpret_cast<const uint8_t *>(message.constData()), size_t(message.size())); };
        QCOMPARE(log().size(), 1);
        message[20] = 0x7c;
        message += QByteArray(200, '\0');
        QCOMPARE(log().size(), 0);
        QRandomGenerator random(7);
        for (int i = 0; i < 100000; ++i) {
            QByteArray any(random.bounded(160), Qt::Uninitialized);
            for (char &c : any)
                c = char(random.bounded(256));
            if (any.size() > 20) {
                any[0] = i % 2 ? 0x45 : 0x60;
                if (i % 3 == 0) // as a message of the kernel
                    any.prepend(QByteArray::fromHex("b0000000000400000000000000000000")).prepend(QByteArray());
            }
            read(any);
            readLog(reinterpret_cast<const uint8_t *>(any.constData()), size_t(any.size()));
        }
    }
};

QTEST_GUILESS_MAIN(TestRules)
#include "tst_rules.moc"
