// SPDX-License-Identifier: GPL-2.0-or-later
#include "guard.h"
#include "nft.h"

#include <cerrno>
#include <ctime>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace Fire;

int64_t awake()
{
    timespec now{};
    clock_gettime(CLOCK_BOOTTIME, &now);
    return int64_t(now.tv_sec) * 1000 + now.tv_nsec / 1000000;
}

Guard::Lock::Lock(const Guard &guard, int seconds)
    : m_fd(open((guard.m_places.run + "/lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600))
{
    for (int i = 0; m_fd >= 0 && flock(m_fd, LOCK_EX | LOCK_NB) != 0 && i < seconds * 50; ++i)
        usleep(20000);
}

Guard::Lock::~Lock()
{
    if (m_fd >= 0)
        close(m_fd);
}

// Only root may have written it: the folder, and the file itself
Guard::Written Guard::read(const std::string &path, std::string &out)
{
    struct stat info{};
    const std::string folder = path.substr(0, path.rfind('/'));
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0)
        return errno == ENOENT ? Nothing : Wrong;
    bool good = fstat(fd, &info) == 0 && S_ISREG(info.st_mode) && info.st_uid == geteuid() && !(info.st_mode & 022) && size_t(info.st_size) <= MostText + 1024;
    good = good && lstat(folder.c_str(), &info) == 0 && S_ISDIR(info.st_mode) && info.st_uid == geteuid() && !(info.st_mode & 022);
    out.clear();
    char part[4096];
    ssize_t n = 0;
    while (good && (n = ::read(fd, part, sizeof part)) > 0 && out.size() <= MostText + 1024)
        out.append(part, size_t(n));
    close(fd);
    return good && n == 0 ? Good : Wrong;
}

// All of it or nothing, also when the power goes away
bool Guard::write(const std::string &folder, const char *name, const std::string &text) const
{
    const std::string path = folder + '/' + name, fresh = path + ".new";
    unlink(fresh.c_str());
    const int fd = open(fresh.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0)
        return false;
    size_t done = 0;
    while (done < text.size()) {
        const ssize_t n = ::write(fd, text.data() + done, text.size() - done);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        done += size_t(n);
    }
    const bool good = done == text.size() && fsync(fd) == 0;
    if (close(fd) != 0 || !good || rename(fresh.c_str(), path.c_str()) != 0) {
        unlink(fresh.c_str());
        return false;
    }
    if (const int there = open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC); there >= 0) {
        fsync(there);
        close(there);
    }
    return true;
}

Guard::Written Guard::confirmed(Config &out) const
{
    std::string text;
    const Written found = read(m_places.etc + "/rules.json", text);
    return found == Good && !Config::parse(text, out) ? Wrong : found;
}

bool Guard::confirm(const Config &config) const { return write(m_places.etc, "rules.json", config.json() + '\n'); }

int64_t Guard::Trial::left() const { return until - awake(); }

// The first line is who and until when, the rest is the configuration
bool Guard::begin(const Trial &trial) const { return write(m_places.run, "trial", std::to_string(trial.user) + ' ' + std::to_string(trial.until) + ' ' + trial.sender + '\n' + trial.config.json()); }

bool Guard::begun() const { return access((m_places.run + "/trial").c_str(), F_OK) == 0; }
void Guard::forget() const { unlink((m_places.run + "/trial").c_str()); }

std::optional<Guard::Trial> Guard::trial() const
{
    std::string text;
    Trial out;
    if (read(m_places.run + "/trial", text) != Good)
        return {};
    const size_t end = text.find('\n');
    char sender[256] = "";
    long long user = 0, until = 0;
    if (end == text.npos || sscanf(text.substr(0, end).c_str(), "%lld %lld %255s", &user, &until, sender) != 3 || !Config::parse(text.substr(end + 1), out.config))
        return {};
    out.user = user;
    out.until = until;
    out.sender = sender;
    return out.left() > 0 ? std::optional(out) : std::nullopt;
}

bool Guard::load(const Config &config, std::string *trouble) const
{
    const std::string quiet = m_places.run + "/quiet", loaded = m_places.run + "/loaded";
    const auto links = config.on ? m_links() : std::vector<Link>();
    if (!config.on) {
        unlink(quiet.c_str());
        unlink(loaded.c_str());
        return Nft::run(noTable(), trouble);
    }
    bool silent = false;
    if (!Nft::run(table(config, links), trouble)) {
        if (!config.notices)
            return false;
        Config less = config;
        less.notices = false; // a kernel without nft_log still protects
        if (!Nft::run(table(less, links), trouble))
            return false;
        silent = true;
    }
    silent ? void(write(m_places.run, "quiet", "")) : void(unlink(quiet.c_str()));
    write(m_places.run, "loaded", Nft::ours());
    return true;
}

bool Guard::restore(std::string *trouble) const
{
    Config config;
    const Written found = confirmed(config);
    if (found == Nothing)
        config = Config(); // off
    // Closed to the outside but for what the network needs, and open to go out: the computer is neither cut off nor bare
    if (found == Wrong)
        config = Config::safe();
    if (load(config, trouble)) {
        if (found == Wrong && trouble)
            *trouble = "the rules can't be read: " + m_places.etc + "/rules.json";
        return found != Wrong;
    }
    Nft::run(noTable()); // rather nothing, and said, than what nobody confirmed
    return false;
}

void Guard::network() const
{
    if (force() == Absent) // off, or turned off by hand with nft or systemctl: that is respected
        return;
    Config config;
    if (const auto running = trial())
        load(running->config);
    else if (confirmed(config) == Good)
        load(config);
}

Guard::Force Guard::force() const
{
    const std::string now = Nft::ours();
    std::string then;
    return now.empty() ? Absent : read(m_places.run + "/loaded", then) == Good && now == then ? Ours : Altered;
}

bool Guard::quiet() const { return access((m_places.run + "/quiet").c_str(), F_OK) == 0; }
