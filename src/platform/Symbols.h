#pragma once

/// @file Symbols.h
/// @brief The system's own icons. iOS only: SF Symbols may be shown there, not shipped.

#include <QImage>
#include <QString>

namespace qdonkey::platform {

/// SF Symbol @p name, black on transparent, fitted into @p side x @p side pixels. Null: unknown.
[[nodiscard]] QImage systemSymbol(const QString& name, int side);

} // namespace qdonkey::platform
