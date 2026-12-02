#include "StatusDot.h"

#include <QPainter>

namespace scrism {

StatusDot::StatusDot(QWidget* parent) : QWidget(parent) {
    setFixedSize(10, 10);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
}

void StatusDot::setKind(Kind kind) {
    if (m_kind == kind) {
        return;
    }
    m_kind = kind;
    update();
}

QColor StatusDot::currentColor() const {
    switch (m_kind) {
        case Kind::Idle:
            return m_idle;
        case Kind::Ok:
            return m_ok;
        case Kind::Busy:
            return m_busy;
        case Kind::Error:
            return m_error;
        case Kind::None:
            break;
    }
    return Qt::transparent;
}

void StatusDot::setIdleColor(const QColor& c) {
    m_idle = c;
    update();
}

void StatusDot::setOkColor(const QColor& c) {
    m_ok = c;
    update();
}

void StatusDot::setBusyColor(const QColor& c) {
    m_busy = c;
    update();
}

void StatusDot::setErrorColor(const QColor& c) {
    m_error = c;
    update();
}

void StatusDot::paintEvent(QPaintEvent*) {
    if (m_kind == Kind::None) {
        return;
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(currentColor());
    painter.drawEllipse(QRectF(rect()).adjusted(1, 1, -1, -1));
}

} // namespace scrism
