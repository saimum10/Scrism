#include "SessionStrip.h"

#include <QHBoxLayout>
#include <QLabel>

namespace scrism {

SessionStrip::SessionStrip(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("SessionStrip"));
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(5);
    const QString names[SessionCount] = {tr("Screen"), tr("Camera"), tr("Webcam")};
    for (int i = 0; i < SessionCount; ++i) {
        if (i > 0) {
            layout->addSpacing(8);
        }
        m_dots[i] = new StatusDot(this);
        m_dots[i]->setKind(StatusDot::Kind::Idle);
        m_names[i] = new QLabel(names[i], this);
        m_names[i]->setObjectName(QStringLiteral("Muted"));
        layout->addWidget(m_dots[i]);
        layout->addWidget(m_names[i]);
    }
}

void SessionStrip::setKind(Session session, StatusDot::Kind kind, const QString& toolTip) {
    if (session < 0 || session >= SessionCount) {
        return;
    }
    m_dots[session]->setKind(kind);
    m_dots[session]->setToolTip(toolTip);
    m_names[session]->setToolTip(toolTip);
}

StatusDot::Kind SessionStrip::kind(Session session) const {
    return m_dots[session]->kind();
}

} // namespace scrism
