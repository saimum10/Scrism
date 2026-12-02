#include "QrCodeView.h"

#include "third_party/qrcodegen/qrcodegen.hpp"

#include <QPainter>
#include <exception>

namespace scrism {

namespace {

// The specification asks for four modules of light border around the code.
constexpr int kQuietZone = 4;
constexpr int kMinimumSide = 200;
constexpr int kPreferredSide = 280;

} // namespace

QrCodeView::QrCodeView(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("QrCodeView"));
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
}

void QrCodeView::setText(const QString& text) {
    m_text = text;
    m_size = 0;
    m_modules.clear();
    if (!text.isEmpty()) {
        try {
            const qrcodegen::QrCode code =
                qrcodegen::QrCode::encodeText(text.toUtf8().constData(), qrcodegen::QrCode::Ecc::MEDIUM);
            m_size = code.getSize();
            m_modules.reserve(m_size * m_size);
            for (int y = 0; y < m_size; ++y) {
                for (int x = 0; x < m_size; ++x) {
                    m_modules.append(code.getModule(x, y));
                }
            }
        } catch (const std::exception&) {
            m_size = 0; // too long for a QR code
            m_modules.clear();
        }
    }
    update();
}

bool QrCodeView::isDark(int x, int y) const {
    if (x < 0 || y < 0 || x >= m_size || y >= m_size) {
        return false;
    }
    return m_modules.at(y * m_size + x);
}

QSize QrCodeView::sizeHint() const {
    return {kPreferredSide, kPreferredSide};
}

QSize QrCodeView::minimumSizeHint() const {
    return {kMinimumSide, kMinimumSide};
}

void QrCodeView::paintEvent(QPaintEvent*) {
    if (m_size == 0) {
        return;
    }
    const int total = m_size + 2 * kQuietZone;
    // Whole pixels per module keep the edges sharp, which scanners prefer.
    const int scale = qMax(1, qMin(width(), height()) / total);
    const int side = total * scale;
    const int left = (width() - side) / 2;
    const int top = (height() - side) / 2;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.fillRect(left, top, side, side, Qt::white);
    for (int y = 0; y < m_size; ++y) {
        for (int x = 0; x < m_size; ++x) {
            if (m_modules.at(y * m_size + x)) {
                painter.fillRect(left + (x + kQuietZone) * scale, top + (y + kQuietZone) * scale,
                                 scale, scale, Qt::black);
            }
        }
    }
}

} // namespace scrism
