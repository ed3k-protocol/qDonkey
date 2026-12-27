#include "app/IconProvider.h"

#include "core/Log.h"
#include "platform/Symbols.h"

#include <QPainter>
#include <QSvgRenderer>

#include <algorithm>
#include <array>

using namespace Qt::StringLiterals;

namespace qdonkey {

namespace {

struct Icon {
    QLatin1StringView id;
    QLatin1StringView material;   // resources/icons/<name>.svg
    QLatin1StringView symbol;     // SF Symbol
};

constexpr std::array kIcons{
    Icon{"transfers"_L1, "swap_vert"_L1, "arrow.up.arrow.down"_L1},
    Icon{"transfers.on"_L1, "swap_vert"_L1, "arrow.up.arrow.down"_L1},
    Icon{"search"_L1, "search"_L1, "magnifyingglass"_L1},
    Icon{"search.on"_L1, "search"_L1, "magnifyingglass"_L1},
    Icon{"chat"_L1, "chat_bubble"_L1, "bubble.left.and.bubble.right"_L1},
    Icon{"chat.on"_L1, "chat_bubble_fill1"_L1, "bubble.left.and.bubble.right.fill"_L1},
    Icon{"shared"_L1, "folder_shared"_L1, "folder"_L1},
    Icon{"shared.on"_L1, "folder_shared_fill1"_L1, "folder.fill"_L1},
    Icon{"core"_L1, "dns"_L1, "server.rack"_L1},
    Icon{"core.on"_L1, "dns_fill1"_L1, "server.rack"_L1},
    Icon{"add"_L1, "add"_L1, "plus"_L1},
    Icon{"more"_L1, "more_vert"_L1, "ellipsis"_L1},
    Icon{"back"_L1, "arrow_back"_L1, "chevron.backward"_L1},
    Icon{"close"_L1, "close"_L1, "xmark"_L1},
    Icon{"send"_L1, "send"_L1, "arrow.up"_L1},
    Icon{"attach"_L1, "attach_file"_L1, "paperclip"_L1},
    Icon{"link"_L1, "link"_L1, "link"_L1},
    Icon{"join"_L1, "login"_L1, "link.badge.plus"_L1},
    Icon{"addfriend"_L1, "person_add"_L1, "person.badge.plus"_L1},
    Icon{"play"_L1, "play_arrow"_L1, "play.fill"_L1},
    Icon{"pause"_L1, "pause"_L1, "pause.fill"_L1},
    Icon{"stop"_L1, "stop"_L1, "stop.fill"_L1},
    Icon{"up"_L1, "arrow_upward"_L1, "arrow.up"_L1},
    Icon{"down"_L1, "arrow_downward"_L1, "arrow.down"_L1},
    Icon{"file"_L1, "description"_L1, "doc"_L1},
    Icon{"music"_L1, "music_note"_L1, "music.note"_L1},
    Icon{"check"_L1, "check"_L1, "checkmark"_L1},
    Icon{"choose"_L1, "unfold_more"_L1, "chevron.up.chevron.down"_L1},
    Icon{"back10"_L1, "replay_10"_L1, "gobackward.10"_L1},
    Icon{"forward30"_L1, "forward_30"_L1, "goforward.30"_L1},
    Icon{"font"_L1, "text_fields"_L1, "textformat.size"_L1},
};

QImage drawSvg(QLatin1StringView name, int side)
{
    QSvgRenderer svg(QStringLiteral(":/icons/%1.svg").arg(name));
    if (!svg.isValid())
        return {};
    QImage out(side, side, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    QPainter p(&out);
    svg.render(&p);
    return out;
}

} // namespace

IconProvider::IconProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

QImage IconProvider::requestImage(const QString& id, QSize* size, const QSize& requested)
{
    const auto it = std::ranges::find(kIcons, id, &Icon::id);
    if (it == kIcons.end()) {
        logWarning(QStringLiteral("No icon named %1").arg(id));
        return {};
    }
    // asked for in logical pixels, a phone has up to three real ones for each
    const int side = std::clamp(std::max(requested.width(), requested.height()), 16, 128) * 3;
    QImage img;
#if defined(Q_OS_IOS)
    img = platform::systemSymbol(it->symbol, side);
#endif
    if (img.isNull())
        img = drawSvg(it->material, side);
    if (size)
        *size = img.size();
    return img;
}

} // namespace qdonkey
