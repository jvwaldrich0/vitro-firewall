// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "client.h"
#include "doors.h"
#include "rows.h"

#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QVariant>
#include <QtQmlIntegration/qqmlintegration.h>

// What the window shows and what it can ask for. Changes are gathered here, and go to the engine together: one password for all.
class Desk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("there is one")
    Q_PROPERTY(bool watched MEMBER m_watched WRITE setWatched NOTIFY changed) // somebody sees the window
    Q_PROPERTY(QString page MEMBER m_page WRITE setPage NOTIFY changed)
    Q_PROPERTY(QString words MEMBER m_words WRITE setWords NOTIFY changed)
    Q_PROPERTY(QVariantMap now READ now NOTIFY changed) // the firewall as it is
    Q_PROPERTY(QVariantMap draft READ draft NOTIFY changed) // as the person wants it
    Q_PROPERTY(bool dirty READ dirty NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed) // a password is being typed
    Q_PROPERTY(int left READ left NOTIFY counted) // seconds of the trial
    Q_PROPERTY(QVariantList nets READ nets NOTIFY changed)
    Q_PROPERTY(QVariantMap found READ found NOTIFY changed) // how many programs can be reached
    Q_PROPERTY(Rows *rules READ rules CONSTANT)
    Q_PROPERTY(Rows *programs READ programs CONSTANT)

public:
    struct Seen {
        Doors doors;
        QHash<QString, QString> names; // of saved networks
    };
    explicit Desk(QObject *parent = nullptr);
    ~Desk() override;

    void setWatched(bool watched);
    void setPage(const QString &page);
    void setWords(const QString &words);
    QVariantMap now() const { return m_now; }
    QVariantMap draft() const;
    bool dirty() const { return m_dirty; }
    bool busy() const { return m_busy; }
    int left() const { return m_client.trial() ? int((m_client.until() - Client::now() + 999) / 1000) : 0; }
    QVariantList nets() const { return m_nets; }
    QVariantMap found() const { return m_found; }
    Rows *rules() { return &m_rules; }
    Rows *programs() { return &m_programs; }

    // Of the draft
    Q_INVOKABLE void choose(const QString &name, bool on); // "other", "homeOpen", "awayOpen", "outOpen", "inside", "notices"
    Q_INVOKABLE void setNetwork(const QString &id, bool home);
    Q_INVOKABLE QString save(int index, const QVariantMap &rule); // -1 is a new one. Answers with what is wrong: "ports", "address", "networks", "many"
    Q_INVOKABLE void remove(int index);
    Q_INVOKABLE bool open(bool udp, int port); // as far as taking a block away does it
    Q_INVOKABLE void shut(bool udp, int port);
    Q_INVOKABLE void discard();
    Q_INVOKABLE QVariantMap blank(bool udp = false, int port = 0) const; // a new rule to begin with
    Q_INVOKABLE QVariantList services() const;

    // With the engine
    Q_INVOKABLE QStringList risks(bool on) const; // what stops with the draft
    Q_INVOKABLE void apply(bool on); // the draft
    Q_INVOKABLE void turnOff(); // what is confirmed, without the draft
    Q_INVOKABLE void keep();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void borrow() { m_client.fetch(true); } // the rules of another user, with a password
    Q_INVOKABLE void refresh();

    Q_INVOKABLE bool exportTo(const QUrl &file) const;
    Q_INVOKABLE bool importFrom(const QUrl &file);
    Q_INVOKABLE void copy(const QString &text) const;

Q_SIGNALS:
    void changed();
    void counted();
    void said(const QString &text, bool good);
    void tried(); // a trial began
    void over(); // nobody answered, and it went back

private:
    void heard(); // from the engine
    void look();
    void show();
    void edited();
    void list();
    void answered(const QString &word, const QString &good);

    Client m_client;
    Fire::Config m_draft = Fire::Config::usual();
    QTimer m_poll, m_look, m_second;
    bool m_watched = false, m_busy = false, m_dirty = false, m_looking = false, m_again = false, m_trying = false;
    QString m_page = QStringLiteral("firewall"), m_words;
    Seen m_seen;
    QVariantMap m_now, m_found;
    QVariantList m_nets;
    Rows m_rules, m_programs;
};
