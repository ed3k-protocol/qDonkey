#pragma once

/// @file QrCodeItem.h
/// @brief Draws a text as QR code (the desktop's qrcodegen), black on white in every theme.

#include <QQuickPaintedItem>
#include <QString>
#include <QtQmlIntegration/qqmlintegration.h>

#include <vector>

namespace qdonkey {

class QrCodeItem : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
    /// false: no text, or more than a code holds
    Q_PROPERTY(bool valid READ isValid NOTIFY textChanged)

public:
    explicit QrCodeItem(QQuickItem* parent = nullptr);

    [[nodiscard]] QString text() const { return m_text; }
    void setText(const QString& text);
    [[nodiscard]] bool isValid() const { return m_size > 0; }
    void paint(QPainter* painter) override;

signals:
    void textChanged();

private:
    QString m_text;
    int m_size = 0;               ///< modules per side
    std::vector<bool> m_modules;  ///< row by row, true: black
};

} // namespace qdonkey
