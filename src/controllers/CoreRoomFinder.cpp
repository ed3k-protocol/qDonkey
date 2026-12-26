#include "controllers/CoreRoomFinder.h"

#include "core/CoreClient.h"

#include "IpcProtocol.h"

#include <QCborMap>
#include <QPointer>

namespace qdonkey {

using eMule::Ipc::IpcMessage;
using eMule::Ipc::IpcMsgType;

CoreRoomFinder::CoreRoomFinder(CoreClient* client, RowModel* joined, QObject* parent)
    : RoomFinder(joined, parent)
    , m_client(client)
{
    connect(client, &CoreClient::sessionStarted, this, [this] {
        m_asked = false;
        setState(false, {});
        setFound({});
        refresh();
    });
    connect(client, &CoreClient::push, this, [this](const IpcMessage& msg) {
        if (msg.type() == IpcMsgType::PushEd3kRoomDirectory)
            refresh();
    });
}

void CoreRoomFinder::askFriends()
{
    m_client->request(IpcMessage(IpcMsgType::AskEd3kFriendRooms), [self = QPointer(this)](const IpcMessage& r) {
        if (!self || !r.isValid())
            return;
        if (CoreClient::ok(r)) {
            self->m_asked = true;
            self->refresh();
            return;
        }
        // -16 one runs or ran within 5 min, -18 no friends
        const qint64 e = r.fieldMap(1).value(QStringLiteral("error")).toInteger();
        self->setState(self->isSearching(), e == -18 ? tr("You have no ed3k friends yet. Search for a word instead")
                                          : e == -16 ? tr("Friends were asked less than 5 minutes ago")
                                                     : tr("The ed3k node is not running"));
    });
}

void CoreRoomFinder::refresh()
{
    if (!m_client->isConnected())
        return;
    m_client->request(IpcMessage(IpcMsgType::GetEd3kRoomDirectory), [self = QPointer(this)](const IpcMessage& r) {
        if (!self || !CoreClient::ok(r))
            return;
        const QCborMap m = r.fieldMap(1);
        const bool searching = m.value(QStringLiteral("searching")).toBool();
        const bool asking = m.value(QStringLiteral("asking")).toBool();
        self->setFound(m.value(QStringLiteral("rooms")).toArray());
        self->setState(searching || asking, searching      ? tr("Searching Kad...")
                                            : asking        ? tr("Asking friends...")
                                            : self->m_asked ? self->resultText()
                                                            : QString());
    });
}

void CoreRoomFinder::startSearch(const QString& words)
{
    IpcMessage msg(IpcMsgType::FindEd3kRooms);
    msg.append(words);
    m_client->request(std::move(msg), [self = QPointer(this)](const IpcMessage& r) {
        if (!self || !r.isValid())
            return;
        if (CoreClient::ok(r)) {
            self->m_asked = true;
            self->refresh();
        } else {
            self->setState(false, tr("The ed3k node is not running"));
        }
    });
}

} // namespace qdonkey
