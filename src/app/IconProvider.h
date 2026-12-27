#pragma once

/// @file IconProvider.h
/// @brief "image://icons/<name>", black: the controls colour it. iOS: SF Symbols, elsewhere
///        Material Symbols (resources/icons).

#include <QQuickImageProvider>

namespace qdonkey {

class IconProvider : public QQuickImageProvider {
public:
    IconProvider();
    QImage requestImage(const QString& id, QSize* size, const QSize& requested) override;
};

} // namespace qdonkey
