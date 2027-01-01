#pragma once

/// @file RoomOutbox.h
/// @brief Room posts on their way to the core. One stays until the core took it: a link that drops
///        in between sends it again after the login, unless the room shows it already.

#include "IpcMessage.h"

#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>

namespace qdonkey {

class CoreClient;

class RoomOutbox : public QObject {
    Q_OBJECT

public:
    explicit RoomOutbox(CoreClient* client, QObject* parent = nullptr);

    /// @p shown: ids of the room's posts known now, none of them is this one
    void add(const QString& room, const QString& text, const QString& replyTo, bool withoutInfo,
             const QSet<QString>& shown);
    /// The core listed its rooms (after a login too): what waits goes out, a post to none of
    /// @p rooms is refused
    void flush(const QSet<QString>& rooms);
    void drop(const QString& room);
    [[nodiscard]] int count(const QString& room) const;

signals:
    void changed();
    /// not sent; @p why may be empty
    void refused(const QString& room, const QString& text, const QString& replyTo, const QString& why);
    /// not sent: the room's info isn't here yet (room.md §2.1)
    void waitsInfo(const QString& room, const QString& text, const QString& replyTo);

private:
    struct Entry {
        int id = 0;
        QString room;
        QString text;
        QString replyTo;
        bool withoutInfo = false;
        QSet<QString> shown;
        qint64 at = 0;         ///< seconds
        bool asked = false;    ///< sent, no answer yet
        bool unsure = false;   ///< sent over a link that dropped: the core may have it
    };

    /// Looks which unsure posts of @p room the core has, then ships the rest
    void check(const QString& room);
    void ship(const QString& room);
    void onAnswer(int id, const eMule::Ipc::IpcMessage& reply);
    [[nodiscard]] QList<Entry>::iterator find(int id);

    CoreClient* m_client = nullptr;
    QList<Entry> m_entries;
    QSet<QString> m_checking;
    QTimer m_slow;   ///< no answer by then: is the link alive?
    int m_nextId = 1;
};

} // namespace qdonkey
