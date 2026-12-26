#include "scan/QrCodeItem.h"

#include "qrcodegen.hpp"

#include <QPainter>

#include <algorithm>
#include <stdexcept>

namespace qdonkey {

QrCodeItem::QrCodeItem(QQuickItem* parent)
    : QQuickPaintedItem(parent)
{
    setAntialiasing(false);
}

void QrCodeItem::setText(const QString& text)
{
    if (text == m_text)
        return;
    m_text = text;
    m_size = 0;
    m_modules.clear();
    if (!text.isEmpty()) {
        try {
            const auto qr = qrcodegen::QrCode::encodeText(text.toUtf8().constData(), qrcodegen::QrCode::Ecc::LOW);
            m_size = qr.getSize();
            m_modules.reserve(size_t(m_size) * size_t(m_size));
            for (int y = 0; y < m_size; ++y)
                for (int x = 0; x < m_size; ++x)
                    m_modules.push_back(qr.getModule(x, y));
        } catch (const std::length_error&) {
            // too long: valid stays false
        }
    }
    emit textChanged();
    update();
}

void QrCodeItem::paint(QPainter* painter)
{
    painter->fillRect(boundingRect(), Qt::white);
    if (m_size == 0)
        return;
    constexpr int quiet = 4;
    const qreal side = std::min(width(), height());
    const qreal step = side / (m_size + 2 * quiet);
    const QPointF from((width() - side) / 2, (height() - side) / 2);
    // edges on whole pixels of the painter: no gaps between modules
    const auto edge = [step](qreal base, int i) { return qRound((base + (i + quiet) * step) * 4) / 4.0; };
    for (int y = 0; y < m_size; ++y)
        for (int x = 0; x < m_size; ++x)
            if (m_modules[size_t(y) * size_t(m_size) + size_t(x)])
                painter->fillRect(QRectF(QPointF(edge(from.x(), x), edge(from.y(), y)),
                                         QPointF(edge(from.x(), x + 1), edge(from.y(), y + 1))), Qt::black);
}

} // namespace qdonkey
