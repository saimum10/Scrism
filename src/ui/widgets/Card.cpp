#include "Card.h"

#include <QLabel>
#include <QVBoxLayout>

namespace scrism {

Card::Card(const QString& title, QWidget* parent) : QFrame(parent) {
    setObjectName(QStringLiteral("Card"));
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(16, 14, 16, 16);
    outer->setSpacing(12);

    auto* heading = new QLabel(title, this);
    heading->setObjectName(QStringLiteral("CardTitle"));
    outer->addWidget(heading);

    m_body = new QVBoxLayout();
    m_body->setContentsMargins(0, 0, 0, 0);
    m_body->setSpacing(8);
    outer->addLayout(m_body);
    outer->addStretch(1); // spare height goes below the content
}

} // namespace scrism
