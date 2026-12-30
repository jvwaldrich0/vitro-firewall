// SPDX-License-Identifier: GPL-2.0-or-later
#include "bus.h"
#include "knock.h"
#include "nft.h"

#include <algorithm>
#include <cstring>
#include <jansson.h>
#include <list>
#include <map>
#include <memory>
#include <net/if.h>
#include <systemd/sd-event.h>
#include <unistd.h>

using namespace Fire;

namespace
{
const char Path[] = "/Engine", Interface[] = NAME ".Engine", Back[] = "waldrich-firewall-back.timer", Unit[] = "waldrich-firewall.service";

int64_t userOf(sd_bus_message *m)
{
    sd_bus_creds *creds = nullptr;
    uid_t user = 0;
    const bool good = sd_bus_query_sender_creds(m, SD_BUS_CREDS_EUID, &creds) >= 0 && sd_bus_creds_get_euid(creds, &user) >= 0;
    sd_bus_creds_unref(creds);
    return good ? int64_t(user) : -1;
}

int say(sd_bus_message *m, const std::string &word) { return sd_bus_reply_method_return(m, "s", word.c_str()); }

class Systemd
{
public:
    explicit Systemd(sd_bus *bus) : m_bus(bus) {}
    bool unit(const char *what, const char *unit) const
    {
        return sd_bus_call_method(m_bus, "org.freedesktop.systemd1", "/org/freedesktop/systemd1", "org.freedesktop.systemd1.Manager", what, nullptr, nullptr, "ss", unit, "replace") >= 0;
    }
    // A trial needs somebody who ends it, whatever happens to this program: only when systemd says that the timer runs
    bool count() const
    {
        if (!unit("RestartUnit", Back))
            return false;
        for (int i = 0; i < 100; ++i, usleep(20000)) {
            sd_bus_message *reply = nullptr;
            const char *path = nullptr;
            char *state = nullptr;
            bool runs = false;
            if (sd_bus_call_method(m_bus, "org.freedesktop.systemd1", "/org/freedesktop/systemd1", "org.freedesktop.systemd1.Manager", "GetUnit", nullptr, &reply, "s", Back) >= 0 && sd_bus_message_read(reply, "o", &path) > 0
                && sd_bus_get_property_string(m_bus, "org.freedesktop.systemd1", path, "org.freedesktop.systemd1.Unit", "ActiveState", nullptr, &state) >= 0)
                runs = strcmp(state, "active") == 0;
            free(state);
            sd_bus_message_unref(reply);
            if (runs)
                return true;
        }
        return false;
    }

private:
    sd_bus *m_bus;
};

class Server
{
public:
    Server(sd_bus *bus, const Places &places)
        : m_bus(bus), m_places(places), m_guard(places, [bus] { return links(bus); }), m_systemd(bus)
    {
    }
    int run();

private:
    struct Asked { // a password is being typed
        Server *server;
        sd_bus_message *message;
        std::string sender;
        int64_t user = -1;
        bool reading = false;
        Config config;
        sd_bus_slot *slot = nullptr;
    };
    struct Watcher {
        std::string name;
        int64_t user;
    };
    static Server &of(void *data) { return *static_cast<Server *>(data); }

    static int state(sd_bus_message *m, void *data, sd_bus_error *);
    static int apply(sd_bus_message *m, void *data, sd_bus_error *);
    static int confirm(sd_bus_message *m, void *data, sd_bus_error *);
    static int revert(sd_bus_message *m, void *data, sd_bus_error *);
    static int watch(sd_bus_message *m, void *data, sd_bus_error *);
    static int answered(sd_bus_message *m, void *data, sd_bus_error *);
    static int gone(sd_bus_message *m, void *data, sd_bus_error *);
    static int knocked(sd_event_source *, int, uint32_t, void *data);
    static int tired(sd_event_source *, uint64_t, void *data);

    bool ask(sd_bus_message *m, const char *action, int64_t user, bool reading, const Config &config);
    std::string change(const Asked &asked);
    std::string told(bool details, const std::string &sender);
    void changed() { sd_bus_emit_signal(m_bus, Path, Interface, "Changed", ""); }
    void rest() // it ends when nobody asks for a while
    {
        if (m_idle)
            sd_event_source_set_time_relative(m_idle, uint64_t(m_places.idle) * 1000000), sd_event_source_set_enabled(m_idle, SD_EVENT_ONESHOT);
    }
    void listen();

    sd_bus *m_bus;
    sd_event *m_event = nullptr;
    sd_event_source *m_idle = nullptr, *m_heard = nullptr;
    const Places &m_places;
    Guard m_guard;
    Systemd m_systemd;
    std::list<Asked> m_asked;
    std::vector<Watcher> m_watchers;
    std::unique_ptr<Log> m_log;
};

// ---- What it says

std::string Server::told(bool details, const std::string &sender)
{
    Config config;
    const auto written = m_guard.confirmed(config);
    const auto trial = m_guard.trial();
    const auto force = m_guard.force();
    const std::unique_ptr<json_t, decltype(&json_decref)> root(json_object(), json_decref);
    json_t *o = root.get();
    const auto flag = [](json_t *to, const char *name, bool value) { json_object_set_new(to, name, json_boolean(value)); };
    const auto put = [](json_t *to, const char *name, const std::string &value) { json_object_set_new(to, name, json_stringn_nocheck(value.data(), value.size())); };
    const auto inside = [](const Config &c) { json_error_t error; const std::string text = c.json(); return json_loads(text.c_str(), 0, &error); };
    put(o, "version", APP_VERSION);
    flag(o, "details", details);
    flag(o, "set", written != Guard::Nothing); // somebody confirmed something once
    const bool on = trial ? trial->config.on : written == Guard::Wrong || config.on;
    flag(o, "on", on);
    flag(o, "works", on && force == Guard::Ours && written != Guard::Wrong);
    if (details) {
        put(o, "trouble", written == Guard::Wrong ? "file" : on && force == Guard::Absent ? "gone" : force == Guard::Altered ? "altered" : !on && force != Guard::Absent ? "left" : on && m_guard.quiet() ? "quiet" : "");
        if (written == Guard::Good)
            json_object_set_new(o, "config", inside(config));
        if (trial) {
            json_t *t = json_object();
            json_object_set_new(t, "left", json_integer(trial->left()));
            flag(t, "mine", trial->sender == sender);
            json_object_set_new(t, "config", inside(trial->config));
            json_object_set_new(o, "trial", t);
        }
        json_t *others = json_array(), *forwarded = json_array();
        const auto rest = Nft::rest();
        for (const auto &other : rest.others)
            json_array_append_new(others, json_stringn_nocheck(other.name.data(), other.name.size()));
        for (const auto &ports : rest.forwarded) {
            json_t *one = json_object();
            flag(one, "udp", ports.udp);
            json_object_set_new(one, "first", json_integer(ports.first));
            json_object_set_new(one, "last", json_integer(ports.last));
            json_array_append_new(forwarded, one);
        }
        json_object_set_new(o, "others", others);
        json_object_set_new(o, "forwarded", forwarded);
    }
    const std::unique_ptr<char, decltype(&free)> text(json_dumps(o, JSON_COMPACT), free);
    return text ? text.get() : "{}";
}

// Who confirmed the rules sees them. Others on this computer only see whether it is on, unless they know the password of an administrator
int Server::state(sd_bus_message *m, void *data, sd_bus_error *)
{
    Server &s = of(data);
    s.rest();
    int wanted = 0;
    if (sd_bus_message_read(m, "b", &wanted) < 0)
        return -EINVAL;
    const int64_t user = userOf(m);
    const std::string sender = sd_bus_message_get_sender(m);
    Config config;
    const auto written = s.m_guard.confirmed(config);
    const auto trial = s.m_guard.trial();
    const bool own = user == 0 || (written == Guard::Good && config.owner >= 0 ? config.owner == user : trial && trial->user == user);
    // before anybody confirmed anything there is nothing to see but the others' tables, and those aren't told
    if (own || (trial && trial->user == user))
        return say(m, s.told(true, sender));
    if (wanted && user >= 0 && s.ask(m, NAME ".read", user, true, {}))
        return 1;
    return say(m, s.told(false, sender));
}

// ---- What it changes

bool Server::ask(sd_bus_message *m, const char *action, int64_t user, bool reading, const Config &config)
{
    const std::string sender = sd_bus_message_get_sender(m);
    if (m_asked.size() >= 8 || std::ranges::any_of(m_asked, [&](const Asked &a) { return a.sender == sender; }))
        return false;
    Asked &asked = m_asked.emplace_back(Asked{this, sd_bus_message_ref(m), sender, user, reading, config});
    sd_bus_message *call = nullptr;
    int r = sd_bus_message_new_method_call(m_bus, &call, "org.freedesktop.PolicyKit1", "/org/freedesktop/PolicyKit1/Authority", "org.freedesktop.PolicyKit1.Authority", "CheckAuthorization");
    if (r >= 0)
        r = sd_bus_message_append(call, "(sa{sv})sa{ss}us", "system-bus-name", 1, "name", "s", sender.c_str(), action, 0, 1, "");
    if (r >= 0)
        r = sd_bus_call_async(m_bus, &asked.slot, call, answered, &asked, UINT64_MAX); // a person types
    sd_bus_message_unref(call);
    if (r < 0) {
        sd_bus_message_unref(asked.message);
        m_asked.pop_back();
        return false;
    }
    sd_event_source_set_enabled(m_idle, SD_EVENT_OFF);
    return true;
}

int Server::answered(sd_bus_message *m, void *data, sd_bus_error *)
{
    auto *asked = static_cast<Asked *>(data);
    Server &s = *asked->server;
    int may = 0;
    if (!sd_bus_message_is_method_error(m, nullptr) && sd_bus_message_enter_container(m, 'r', "bba{ss}") >= 0)
        if (sd_bus_message_read(m, "b", &may) < 0)
            may = 0;
    // who asked may be gone since: then nobody is there to confirm, nor wants it any more
    sd_bus_creds *creds = nullptr;
    const bool there = sd_bus_get_name_creds(s.m_bus, asked->sender.c_str(), 0, &creds) >= 0;
    sd_bus_creds_unref(creds);
    if (there)
        say(asked->message, asked->reading ? s.told(may, asked->sender) : may ? s.change(*asked) : "denied");
    sd_bus_message_unref(asked->message);
    sd_bus_slot_unref(asked->slot);
    s.m_asked.remove_if([&](const Asked &one) { return &one == asked; });
    s.rest();
    return 0;
}

// It is all decided from what is read here and now, under the lock: between the question and the password much can happen
std::string Server::change(const Asked &asked)
{
    const Guard::Lock lock(m_guard);
    Config now, next = asked.config;
    const auto written = m_guard.confirmed(now);
    const auto trial = m_guard.trial();
    if (trial && !(trial->sender == asked.sender && !next.on))
        return "busy";
    if (written == Guard::Good && now.revision != next.revision)
        return "changed";
    ++next.revision;
    next.owner = asked.user;
    std::string trouble;
    if (!next.on) { // nobody is locked out by this
        if (!m_guard.confirm(next))
            return "write";
        const bool good = m_guard.load(next, &trouble);
        m_guard.forget();
        m_systemd.unit("StopUnit", Back);
        m_systemd.unit("StopUnit", Unit);
        changed();
        return good ? "done" : "kernel";
    }
    const Guard::Trial begun{next, asked.sender, asked.user, awake() + m_places.trial * 1000};
    // First the one who ends it, then the trial, then the rules: wherever this is cut, what was confirmed comes back
    if (!m_systemd.count())
        return "timer";
    if (!m_guard.begin(begun) || !m_guard.load(next, &trouble)) {
        const bool kernel = !trouble.empty();
        m_guard.forget();
        m_systemd.unit("StopUnit", Back);
        if (kernel)
            fprintf(stderr, "nftables: %s\n", trouble.c_str());
        return kernel ? "kernel" : "write";
    }
    listen();
    changed();
    return "trial";
}

int Server::apply(sd_bus_message *m, void *data, sd_bus_error *)
{
    Server &s = of(data);
    s.rest();
    const char *text = nullptr;
    if (sd_bus_message_read(m, "s", &text) < 0)
        return -EINVAL;
    Config next, now;
    const int64_t user = userOf(m);
    if (user < 0 || strlen(text) > MostText || !Config::parse(text, next))
        return say(m, "wrong"); // nobody is asked for a password for this
    if (s.m_guard.trial() && next.on)
        return say(m, "busy");
    const auto written = s.m_guard.confirmed(now);
    if (written == Guard::Good && now.revision != next.revision)
        return say(m, "changed");
    const char *action = !next.on ? (now.on || s.m_guard.begun() ? NAME ".off" : NAME ".change") : written == Guard::Good && now.on ? NAME ".change" : NAME ".on";
    return s.ask(m, action, user, false, next) ? 1 : say(m, "busy");
}

int Server::confirm(sd_bus_message *m, void *data, sd_bus_error *)
{
    Server &s = of(data);
    s.rest();
    const Guard::Lock lock(s.m_guard);
    const auto trial = s.m_guard.trial();
    if (!trial)
        return say(m, "over");
    if (trial->sender != sd_bus_message_get_sender(m)) // only who began it, and knows that a person saw it work
        return say(m, "denied");
    if (!s.m_guard.confirm(trial->config))
        return say(m, "write"); // and it goes back by itself
    s.m_guard.forget();
    s.m_systemd.unit("StopUnit", Back);
    s.m_systemd.unit("StartUnit", Unit); // from now on "systemctl stop waldrich-firewall" takes it away
    s.changed();
    return say(m, "done");
}

int Server::revert(sd_bus_message *m, void *data, sd_bus_error *)
{
    Server &s = of(data);
    s.rest();
    const Guard::Lock lock(s.m_guard);
    const auto trial = s.m_guard.trial();
    if (!trial)
        return say(m, "over");
    if (trial->sender != sd_bus_message_get_sender(m))
        return say(m, "denied");
    s.m_guard.restore();
    s.m_guard.forget();
    s.m_systemd.unit("StopUnit", Back);
    s.listen();
    s.changed();
    return say(m, "done");
}

// ---- Who was kept out

int Server::watch(sd_bus_message *m, void *data, sd_bus_error *)
{
    Server &s = of(data);
    s.rest();
    const std::string sender = sd_bus_message_get_sender(m);
    const int64_t user = userOf(m);
    Config config;
    if (user < 0 || s.m_guard.confirmed(config) != Guard::Good || config.owner != user)
        return say(m, "denied");
    if (std::ranges::none_of(s.m_watchers, [&](const Watcher &w) { return w.name == sender; })) {
        if (s.m_watchers.size() >= 8)
            return say(m, "busy");
        s.m_watchers.push_back({sender, user});
    }
    s.listen();
    return say(m, s.m_log ? "done" : config.notices ? "kernel" : "off");
}

int Server::gone(sd_bus_message *m, void *data, sd_bus_error *)
{
    Server &s = of(data);
    const char *name = nullptr, *before = nullptr, *after = nullptr;
    if (sd_bus_message_read(m, "sss", &name, &before, &after) >= 0 && !*after && std::erase_if(s.m_watchers, [&](const Watcher &w) { return w.name == name; })) {
        s.listen();
        s.rest();
    }
    return 0;
}

// The kernel is only listened to while somebody wants to know
void Server::listen()
{
    Config config;
    const auto trial = m_guard.trial();
    const bool wanted = !m_watchers.empty() && (trial ? trial->config.notices : m_guard.confirmed(config) == Guard::Good && config.on && config.notices);
    if (wanted == bool(m_log))
        return;
    m_heard = sd_event_source_disable_unref(m_heard);
    m_log.reset();
    if (!wanted)
        return;
    m_log = std::make_unique<Log>();
    if (m_log->fd() < 0 || sd_event_add_io(m_event, &m_heard, m_log->fd(), EPOLLIN, knocked, this) < 0)
        m_log.reset();
}

int Server::knocked(sd_event_source *, int, uint32_t, void *data)
{
    Server &s = of(data);
    Config config;
    if (s.m_guard.confirmed(config) != Guard::Good)
        config.owner = -1;
    for (const Knock &knock : s.m_log->take()) {
        char name[IF_NAMESIZE] = "";
        if_indextoname(unsigned(knock.link), name);
        for (const Watcher &w : s.m_watchers)
            if (w.user == config.owner)
                sd_bus_emit_signal_to(s.m_bus, w.name.c_str(), Path, Interface, "Blocked", "bqss", int(knock.udp), knock.port, knock.from.text().c_str(), Fire::nameable(name) ? name : "");
    }
    return 0;
}

// ---- Beginning and end

int Server::tired(sd_event_source *, uint64_t, void *data)
{
    Server &s = of(data);
    if (!s.m_asked.empty() || !s.m_watchers.empty())
        return 0;
    // who asks from now on starts it again; who asked before is still answered
    sd_bus_release_name(s.m_bus, NAME ".Engine");
    while (sd_bus_process(s.m_bus, nullptr) > 0) { }
    if (s.m_asked.empty())
        return sd_event_exit(s.m_event, 0);
    return 0;
}

int Server::run()
{
    static const sd_bus_vtable table[] = {
        SD_BUS_VTABLE_START(0),
        SD_BUS_METHOD("State", "b", "s", state, SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("Apply", "s", "s", apply, SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("Confirm", "", "s", confirm, SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("Revert", "", "s", revert, SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_METHOD("Watch", "", "s", watch, SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_SIGNAL("Changed", "", 0),
        SD_BUS_SIGNAL("Blocked", "bqss", 0),
        SD_BUS_VTABLE_END,
    };
    int r = sd_event_new(&m_event);
    const auto then = [&r](int result) { r = r < 0 ? r : result; };
    then(sd_bus_attach_event(m_bus, m_event, 0));
    then(sd_bus_add_object_vtable(m_bus, nullptr, Path, Interface, table, this));
    then(sd_bus_match_signal(m_bus, nullptr, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameOwnerChanged", gone, this));
    then(sd_event_add_time_relative(m_event, &m_idle, CLOCK_MONOTONIC, uint64_t(m_places.idle) * 1000000, 0, tired, this));
    then(sd_bus_request_name(m_bus, Interface, 0));
    then(sd_event_loop(m_event));
    m_heard = sd_event_source_disable_unref(m_heard);
    m_idle = sd_event_source_disable_unref(m_idle);
    sd_bus_detach_event(m_bus);
    sd_event_unref(m_event);
    if (r < 0)
        fprintf(stderr, "waldrich-firewall-engine: %s\n", strerror(-r));
    return r < 0 ? 1 : 0;
}
}

int serve(sd_bus *bus, const Places &places) { return Server(bus, places).run(); }

int console(sd_bus *bus, const Places &places, const std::string &what)
{
    const Guard guard(places, [bus] { return links(bus); });
    if (what == "status") {
        Config config;
        const auto written = guard.confirmed(config);
        const auto force = guard.force();
        const bool trial = guard.trial().has_value();
        printf("%s%s\n", force == Guard::Absent ? "off: no rules are loaded" : force == Guard::Ours ? "on: the rules are loaded" : "on, but somebody else changed the rules", trial ? " (on trial)" : "");
        printf("confirmed: %s\n", written == Guard::Wrong ? "can't be read" : config.on ? "on" : "off");
        return force == Guard::Absent && config.on ? 1 : 0;
    }
    const Guard::Lock lock(guard);
    std::string trouble;
    if (what == "load") {
        const bool good = guard.restore(&trouble);
        if (!trouble.empty())
            fprintf(stderr, "%s\n", trouble.c_str());
        return good ? 0 : 3;
    }
    if (what == "back") { // the time is over
        if (!guard.begun())
            return 0;
        const bool good = guard.restore(&trouble);
        guard.forget();
        if (!trouble.empty())
            fprintf(stderr, "%s\n", trouble.c_str());
        return good ? 0 : 3;
    }
    if (what == "network") {
        guard.network();
        return 0;
    }
    if (what == "off" || what == "unload") { // for good, or until the computer starts again
        if (what == "unload" && guard.trial()) // systemd is late: it was turned on again meanwhile
            return 0;
        bool good = Nft::run(noTable(), &trouble);
        guard.forget();
        if (what == "off") {
            Config config;
            if (guard.confirmed(config) == Guard::Good && config.on) {
                config.on = false;
                ++config.revision;
                good = guard.confirm(config) && good;
            } else if (guard.confirmed(config) == Guard::Wrong) {
                good = unlink((places.etc + "/rules.json").c_str()) == 0 && good;
            }
        }
        if (!trouble.empty())
            fprintf(stderr, "%s\n", trouble.c_str());
        return good ? 0 : 1;
    }
    return 2;
}
