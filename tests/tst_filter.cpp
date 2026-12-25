// SPDX-License-Identifier: GPL-3.0-or-later
// The table in a kernel, with real connections from another computer over a cable, by IPv4 and IPv6. See lab.h for where.
#include "knock.h"
#include "lab.h"
#include "rules.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <atomic>
#include <thread>

using namespace Fire;
using namespace Lab;

static const std::string Cable = "01234567-89ab-cdef-0123-456789abcdef";

static Rule ports(int port, Rule::From from = Rule::Local, bool allow = true)
{
    Rule r;
    r.tcp = r.udp = true;
    r.first = r.last = uint16_t(port);
    r.from = from;
    r.allow = allow;
    return r;
}

class TestFilter : public QObject
{
    Q_OBJECT

    QHash<int, int> m_udp;
    static void load(const Config &c, const std::string &network = Cable, const std::string &interface = "lab0")
    {
        std::string why;
        if (!Nft::run(table(c, {{interface, network}}), &why))
            QFAIL(why.c_str());
        QVERIFY(!Nft::ours().empty());
    }
    static Config home()
    {
        Config c = Config::usual();
        c.on = true;
        c.networks = {{Cable, true}};
        return c;
    }
    bool udp(const char *from, int port) { return Lab::udp(m_udp.value(port), from, port); }

private Q_SLOTS:
    void initTestCase()
    {
        NEEDS_NETWORK
        for (const int port : {22, 80, 1716, 5353, 9000, 5555}) {
            door(SOCK_STREAM, port);
            m_udp[port] = door(SOCK_DGRAM, port);
        }
    }
    void cleanup()
    {
        if (Lab::trouble.isEmpty())
            Nft::run(noTable());
    }

    void open() // the lab itself: without rules all of it gets here
    {
        QVERIFY(Nft::ours().empty());
        for (const char *from : {Home, Home6, Away, Away6}) {
            QCOMPARE(tcp(from, 22), 'o');
            QCOMPARE(tcp(from, 23), 'r');
            QVERIFY(udp(from, 9000));
            QCOMPARE(ping(from), 'o');
        }
    }

    void usual()
    {
        load(home());
        for (const char *from : {Home, Home6}) {
            QCOMPARE(tcp(from, 22), 's');
            QCOMPARE(tcp(from, 1716), 'o'); // KDE Connect
            QVERIFY(udp(from, 1716));
            QVERIFY(udp(from, 5353));
            QVERIFY(!udp(from, 9000));
            QCOMPARE(ping(from), 'o');
        }
        for (const char *from : {Away, Away6}) {
            QCOMPARE(tcp(from, 1716), 's');
            QVERIFY(!udp(from, 1716));
            QCOMPARE(ping(from), 's');
        }
    }

    void discovery() // KDE Connect looks for others with a broadcast
    {
        const int four = door(SOCK_DGRAM, 1717, false);
        load(home());
        QVERIFY(Lab::udp(four, Home, 1717, 0, "192.168.88.255"));
        QVERIFY(Lab::udp(four, Home, 1717, 0, "255.255.255.255"));
        load(home(), "");
        QVERIFY(!Lab::udp(four, Home, 1717, 0, "192.168.88.255"));
        close(four);
    }

    void outgoing() // what begins here works, and so does its answer
    {
        load(home(), "");
        QCOMPARE(wish('l', Home, Home, 0, 0, 7001), 'o');
        const int fd = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_storage to;
        const socklen_t size = place(to, Home, 7001);
        QCOMPARE(::connect(fd, reinterpret_cast<sockaddr *>(&to), size), 0);
        close(fd);
    }

    void goesOn() // a connection from before isn't cut
    {
        load(home());
        const int door = Lab::door(SOCK_STREAM, 7777);
        Config c = home();
        c.rules.push_back(ports(7777));
        load(c);
        QCOMPARE(tcp(Home, 7777), 'o');
        QCOMPARE(Lab::waiting.takeLast(), door);
        const int one = accept(door, nullptr, nullptr);
        QVERIFY(one >= 0);
        load(home());
        QCOMPARE(tcp(Home, 7777), 's'); // a new one is
        load(home(), ""); // and in a network that isn't home either
        char word = 0;
        pollfd p{one, POLLIN, 0};
        QCOMPARE(wish('s', Home, Here), 'o');
        QVERIFY(poll(&p, 1, 1000) > 0 && read(one, &word, 1) == 1 && word == 'x');
        close(one);
        close(door);
    }

    void own() // this computer and itself
    {
        load(Config::safe(), "");
        const int fd = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_storage to;
        const socklen_t size = place(to, "127.0.0.1", 22);
        QCOMPARE(::connect(fd, reinterpret_cast<sockaddr *>(&to), size), 0);
        close(fd);
        const int other = socket(AF_INET, SOCK_STREAM, 0);
        place(to, Here, 22); // also by its address in the network
        QCOMPARE(::connect(other, reinterpret_cast<sockaddr *>(&to), size), 0);
        close(other);
    }

    void needed() // DHCP and neighbours, with everything closed
    {
        load(Config::safe(), "");
        const int client = door(SOCK_DGRAM, 68, false), client6 = door(SOCK_DGRAM, 546);
        QVERIFY(Lab::udp(client, Home, 68, 67));
        QVERIFY(!Lab::udp(client, Home, 68, 6767));
        QCOMPARE(tcp(Home, 68), 's');
        QVERIFY(!Lab::udp(client6, Home6, 546, 547)); // a server is on the link itself
        close(client);
        close(client6);
        // IPv6 finds the other computer only when its questions get through. This makes the kernel forget what it knew
        const int any = socket(AF_INET, SOCK_DGRAM, 0);
        ifreq ask{};
        qstrncpy(ask.ifr_name, "lab0", IFNAMSIZ);
        QCOMPARE(ioctl(any, SIOCGIFFLAGS, &ask), 0);
        for (int i = 0; i < 2; ++i) {
            ask.ifr_flags ^= IFF_NOARP;
            QCOMPARE(ioctl(any, SIOCSIFFLAGS, &ask), 0);
        }
        close(any);
        QCOMPARE(tcp(Home6, 22), 's');
        QCOMPARE(wish('l', Home6, Home6, 0, 0, 7002), 'o');
        const int to = socket(AF_INET6, SOCK_STREAM, 0);
        sockaddr_storage there;
        const socklen_t size = place(there, Home6, 7002);
        QCOMPARE(::connect(to, reinterpret_cast<sockaddr *>(&there), size), 0);
        close(to);
    }

    void kinds() // the rules of each kind of network
    {
        Config c = home();
        c.rules.push_back(ports(80));
        c.rules.back().home = false;
        c.rules.back().away = true;
        load(c);
        QCOMPARE(tcp(Home, 80), 's');
        QCOMPARE(tcp(Home, 1716), 'o');
        load(c, "another");
        QCOMPARE(tcp(Home, 80), 'o');
        QCOMPARE(tcp(Home, 1716), 's');
        c.other = true;
        load(c, "another");
        QCOMPARE(tcp(Home, 1716), 'o');
        c.networks[0].home = false;
        load(c);
        QCOMPARE(tcp(Home, 1716), 's');
        load(c, Cable, "lab1"); // a rule for one interface isn't for another
        QCOMPARE(tcp(Home, 1716), 'o');
    }

    void said_data()
    {
        QTest::addColumn<int>("seed");
        for (int i = 1; i <= 8; ++i)
            QTest::addRow("%d", i) << i;
    }
    void said() // what the window says about a port is what the kernel does
    {
        QFETCH(int, seed);
        srand(unsigned(seed));
        Config c = home();
        c.homeOpen = rand() % 4 == 0;
        c.rules.clear();
        static const char *const who[] = {"192.168.88.0/24", "192.168.88.1", "203.0.113.0/24", "fd00:88::/64", "2001:db8::50", "10.0.0.0/8"};
        for (int i = rand() % 7; i >= 0; --i) {
            Rule r = ports(std::array{22, 80, 9000}[size_t(rand() % 3)], Rule::From(rand() % 3), rand() % 3 != 0);
            r.tcp = rand() % 3;
            r.udp = !r.tcp || rand() % 2;
            if (rand() % 3 == 0)
                r.first = uint16_t(r.first - 5), r.last = uint16_t(r.last + 60);
            if (r.from == Rule::Only)
                QVERIFY(Address::parse(who[rand() % 6], r.only));
            c.rules.push_back(r);
        }
        load(c);
        for (const char *from : {Home, Home6, Away, Away6})
            for (const int port : {22, 80, 9000}) {
                Address a;
                QVERIFY(Address::parse(from, a));
                const bool one = passes(c, true, false, uint16_t(port), a), two = passes(c, true, true, uint16_t(port), a);
                const char t = tcp(from, port);
                const bool u = udp(from, port);
                QVERIFY2((t == 'o') == one && u == two, qPrintable(QString::fromLatin1("%1 port %2: TCP %3, said %4; UDP %5, said %6; ").arg(QLatin1String(from)).arg(port).arg(QLatin1Char(t)).arg(one).arg(u).arg(two) + QString::fromStdString(Nft::ours()).section(QLatin1String("chain in_home"), 1)));
                const Reach r = reach(c, true, false, uint16_t(port));
                QVERIFY(!(r == Nobody && one) && !(r == Everybody && !one && a.local()));
            }
    }

    void inside() // containers and virtual machines
    {
        const std::initializer_list<std::pair<const char *, bool>> names{{"docker0", true}, {"br-1a2b3c4d5e6f", true}, {"virbr0", true}, {"podman1", true}, {"br-lan", false}, {"br-eth0", false}, {"br0", false}, {"docker1", false}};
        const auto way = [](int n) { return wish('t', ("192.168." + QByteArray::number(n) + ".1").constData(), ("192.168." + QByteArray::number(n) + ".10").constData(), 22); };
        int n = 100;
        for (const auto &[name, in] : names) {
            QVERIFY(another(name, ++n));
            char got = 's';
            for (int i = 0; i < 40 && got != 'o'; ++i) // without rules; the kernel takes up to a second to use a new cable
                got = way(n);
            QCOMPARE(got, 'o');
        }
        Config c = home();
        load(c, "", "x");
        QCOMPARE(tcp(Home, 22), 's');
        n = 100;
        for (const auto &[name, in] : names) {
            QVERIFY2((way(++n) == 'o') == in, name);
            QCOMPARE(inner(name), in);
        }
        c.inside = false;
        load(c, "", "x");
        const int dns = door(SOCK_DGRAM, 53);
        QCOMPARE(way(103), 's'); // virbr0
        QVERIFY(Lab::udp(dns, "192.168.103.1", 53, 0, "192.168.103.10")); // they can't do without
        close(dns);
    }

    void others() // the tables of others stay as they are, and what they drop stays dropped
    {
        std::string why;
        QVERIFY2(Nft::run("table ip docker { chain f { type filter hook forward priority filter; policy drop; }; chain i { type filter hook input priority filter; policy accept; tcp dport 22 drop; }; }", &why), why.c_str());
        Config c = home();
        c.rules.push_back(ports(22));
        c.rules.push_back(ports(80));
        load(c);
        QCOMPARE(tcp(Home, 22), 's');
        QCOMPARE(tcp(Home, 80), 'o');
        QVERIFY(Nft::rest().others.empty());
        QVERIFY(Nft::run(noTable()));
        QCOMPARE(tcp(Home, 22), 's');
        QVERIFY(Nft::run("delete table ip docker"));
        QCOMPARE(tcp(Home, 22), 'o');
    }

    void atOnce() // from one configuration to another there is no moment without
    {
        load(home());
        std::atomic_bool stop = false;
        std::atomic_int rounds = 0;
        std::thread other([&] {
            while (!stop) {
                Config c = home();
                c.rules.push_back(ports(100 + rounds % 50));
                Nft::run(table(c, {{"lab0", Cable}}));
                ++rounds;
            }
        });
        int through = 0;
        for (int i = 0; i < 40; ++i)
            through += wish('t', Home, Here, 22, 40) != 's';
        stop = true;
        other.join();
        QCOMPARE(through, 0);
        QVERIFY(rounds > 10);
    }

    void full() // as many rules as there may be
    {
        Config c = home();
        for (int i = int(c.rules.size()); i < int(MostRules); ++i)
            c.rules.push_back(ports(2000 + i));
        QElapsedTimer clock;
        clock.start();
        load(c);
        qInfo("%d rules in %lld ms", int(MostRules), clock.elapsed());
        QCOMPARE(tcp(Home, 22), 's');
    }

    void closedOut()
    {
        NEEDS_NETWORK
        NEEDS_MODULE("nft_reject_inet")
        QCOMPARE(wish('l', Home, Home, 0, 0, 7003), 'o');
        QCOMPARE(wish('l', Home, Home, 0, 0, 1740), 'o');
        const auto go = [](int port) {
            const int fd = socket(AF_INET, SOCK_STREAM, 0);
            sockaddr_storage to;
            const socklen_t size = place(to, Home, port);
            const int error = ::connect(fd, reinterpret_cast<sockaddr *>(&to), size) == 0 ? 0 : errno;
            close(fd);
            return error;
        };
        Config c = home();
        c.rules.push_back(ports(7003, Rule::Anywhere, false));
        c.rules.back().out = true;
        load(c);
        QCOMPARE(go(7003), ECONNREFUSED); // told at once
        QCOMPARE(go(1740), 0);
        c.rules.pop_back();
        c.outOpen = false;
        load(c);
        QCOMPARE(go(7003), ECONNREFUSED);
        QCOMPARE(go(1740), 0); // KDE Connect was let in, so it may look for others too
        QCOMPARE(tcp(Home, 1716), 'o');
        c.rules.push_back(ports(7003));
        c.rules.back().out = true;
        load(c);
        QCOMPARE(go(7003), 0);
    }

    void knocks()
    {
        NEEDS_NETWORK
        NEEDS_MODULE("nft_log")
        NEEDS_MODULE("nft_limit")
        NEEDS_MODULE("nfnetlink_log")
        Config c = home();
        c.notices = true;
        load(c);
        Log log;
        QVERIFY(log.fd() >= 0);
        QCOMPARE(tcp(Home, 22), 's');
        udp(Home6, 9000);
        udp(Away, 9000);
        QCOMPARE(tcp(Home, 1716), 'o');
        const auto all = [&] { // the kernel gathers them for up to a second
            std::vector<Knock> out;
            for (int i = 0; i < 14; ++i) {
                QTest::qWait(100);
                for (const Knock &k : log.take())
                    out.push_back(k);
            }
            return out;
        };
        const auto heard = all();
        const auto of = [&](const char *from, bool udp, int port) {
            Address a;
            Address::parse(from, a);
            return std::ranges::count_if(heard, [&](const Knock &k) { return k.from == a && k.udp == udp && k.port == port && k.link == int(if_nametoindex("lab0")); });
        };
        QVERIFY(of(Home, false, 22) >= 1);
        QCOMPARE(of(Home6, true, 9000), 1);
        QCOMPARE(of(Away, true, 9000), 1);
        QCOMPARE(of(Home, false, 1716), 0);
        for (int i = 0; i < 300; ++i) // a scan
            wish('u', Home, Here, 10000 + i, 0);
        const size_t told = all().size();
        QVERIFY2(told > 5 && told < 60, qPrintable(QString::number(told)));
        for (const char *group : {"192.168.88.255", "255.255.255.255"}) // what is said to everybody isn't about us
            wish('u', Home, group, 137);
        for (const Knock &k : all())
            QVERIFY(k.port != 137);
        Log second; // one at a time: the group is taken
        QCOMPARE(second.fd(), -1);
    }
};

int main(int argc, char **argv)
{
    Lab::enter();
    Lab::second();
    QCoreApplication app(argc, argv);
    TestFilter test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_filter.moc"
