#include "chat/RoomFinder.h"

#include <QCborMap>
#include <QSet>
#include <QUrlQuery>

#include <algorithm>

namespace qdonkey {

RoomFinder::RoomFinder(RowModel* joined, QObject* parent)
    : QObject(parent)
    , m_rooms(new RowModel(QStringLiteral("key"),
                           {QStringLiteral("key"), QStringLiteral("link"), QStringLiteral("title"), QStringLiteral("about"),
                            QStringLiteral("moderated"), QStringLiteral("media"), QStringLiteral("official"),
                            QStringLiteral("member"), QStringLiteral("friends")},
                           this))
    , m_joined(joined)
{
    connect(m_joined, &RowModel::countChanged, this, &RoomFinder::markJoined);
    setFound({});
}

void RoomFinder::search(const QString& words)
{
    const QString w = words.simplified();
    const QStringList list = w.split(u' ');
    if (std::ranges::none_of(list, [](const QString& x) { return x.size() >= 3; })) {
        setState(m_searching, tr("Enter a word of at least 3 characters"));
        return;
    }
    startSearch(w);
}

QString RoomFinder::heldRoom(const QString& key) const
{
    for (int i = 0; i < m_joined->count(); ++i)
        if (const QVariantMap r = m_joined->get(i); keyOf(r.value(QStringLiteral("link")).toString()) == key)
            return r.value(QStringLiteral("room")).toString();
    return {};
}

QString RoomFinder::keyOf(const QString& link)
{
    const QUrlQuery q(link.mid(link.indexOf(u'?') + 1));
    return (QStringLiteral("key=") + q.queryItemValue(QStringLiteral("key")) + QStringLiteral("&id=")
            + q.queryItemValue(QStringLiteral("id"))).toLower();
}

QString RoomFinder::nameOf(const QString& link)
{
    if (const QString dn = QUrlQuery(link.mid(link.indexOf(u'?') + 1)).queryItemValue(QStringLiteral("dn"), QUrl::FullyDecoded).simplified();
        !dn.isEmpty())
        return dn;
    const QString key = keyOf(link);
    for (const auto& e : eMule::ed3k::officialRooms())
        if (keyOf(e.link) == key)
            return e.title;
    return {};
}

void RoomFinder::fillRoom(QVariantMap& row)
{
    const QString title = QStringLiteral("title");
    const auto is = [&row](const char* field) { return row.value(QLatin1StringView(field)).toBool(); };
    const bool hasInfo = row.contains(QStringLiteral("hasInfo")) ? is("hasInfo") : !row.value(title).toString().isEmpty();
    // the page says so itself where a key, an admit or a ban is in the way
    const bool loading = !hasInfo && !is("notAdmitted") && !is("keyMissing") && !is("banned");
    row.insert(QStringLiteral("loading"), loading);
    if (row.value(title).toString().isEmpty()) {
        const QString name = nameOf(row.value(QStringLiteral("link")).toString());
        row.insert(title, !name.isEmpty() ? name : loading ? tr("Loading room...") : tr("Unnamed room"));
    }
}

// ---------------------------------------------------------------------------
// Protected
// ---------------------------------------------------------------------------

void RoomFinder::setState(bool searching, const QString& status)
{
    if (searching == m_searching && status == m_status)
        return;
    m_searching = searching;
    m_status = status;
    emit changed();
}

void RoomFinder::setFound(const QCborArray& rows)
{
    m_found = rows;
    markJoined();
}

QCborMap RoomFinder::rowOf(const eMule::ed3k::RoomListEntry& e)
{
    return QCborMap{{QStringLiteral("link"), e.link},
                    {QStringLiteral("title"), e.title},
                    {QStringLiteral("about"), e.about},
                    {QStringLiteral("moderated"), e.moderated},
                    {QStringLiteral("media"), e.media},
                    {QStringLiteral("official"), e.official}};
}

QString RoomFinder::resultText() const
{
    const auto n = std::ranges::count_if(m_found, [](const QCborValue& v) {
        return !v.toMap().value(QStringLiteral("official")).toBool();
    });
    return n == 0 ? tr("No other rooms found") : tr("%n room(s) found", nullptr, int(n));
}

// ---------------------------------------------------------------------------
// Private
// ---------------------------------------------------------------------------

void RoomFinder::markJoined()
{
    QSet<QString> held;
    for (int i = 0; i < m_joined->count(); ++i)
        held.insert(keyOf(m_joined->get(i).value(QStringLiteral("link")).toString()));

    QSet<QString> have;
    QCborArray official, others;
    const auto add = [&](QCborMap row) {
        const QString key = keyOf(row.value(QStringLiteral("link")).toString());
        if (have.contains(key))
            return;
        have.insert(key);
        row.insert(QStringLiteral("key"), key);
        row.insert(QStringLiteral("member"), held.contains(key));
        (row.value(QStringLiteral("official")).toBool() ? official : others).append(row);
    };
    for (const QCborValue& v : std::as_const(m_found))
        add(v.toMap());
    for (const auto& e : eMule::ed3k::officialRooms())
        add(rowOf(e));
    for (const QCborValue& v : std::as_const(others))
        official.append(v);
    m_rooms->setRows(official);
}

} // namespace qdonkey
