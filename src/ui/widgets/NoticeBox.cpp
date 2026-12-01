#include "NoticeBox.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QStyle>

namespace scrism {

NoticeBox::NoticeBox(QWidget* parent) : QFrame(parent) {
    setObjectName(QStringLiteral("Notice"));
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(12, 8, 12, 8);
    m_label = new QLabel(this);
    m_label->setWordWrap(true);
    m_label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_label);
    hide();
}

void NoticeBox::setNotice(const QString& text, Kind kind) {
    const char* name = "info";
    switch (kind) {
        case Kind::Ok:
            name = "ok";
            break;
        case Kind::Warning:
            name = "warning";
            break;
        case Kind::Error:
            name = "error";
            break;
        case Kind::Info:
            break;
    }
    m_label->setText(text);
    const QString kindName = QString::fromLatin1(name);
    if (property("kind").toString() != kindName) {
        setProperty("kind", kindName);
        style()->unpolish(this);
        style()->polish(this);
    }
    setVisible(!text.isEmpty());
}

void NoticeBox::clearNotice() {
    m_label->clear();
    hide();
}

QString NoticeBox::text() const {
    return isHidden() ? QString() : m_label->text();
}

} // namespace scrism
