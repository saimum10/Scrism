#include "SectionPage.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QStyle>
#include <QVBoxLayout>

namespace scrism {

SectionPage::SectionPage(const QString& title, const QString& subtitle, QWidget* parent)
    : QWidget(parent) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(28, 22, 28, 16);
    outer->setSpacing(12);

    auto* titleLabel = new QLabel(title, this);
    titleLabel->setObjectName(QStringLiteral("PageTitle"));
    outer->addWidget(titleLabel);

    auto* subtitleLabel = new QLabel(subtitle, this);
    subtitleLabel->setObjectName(QStringLiteral("Muted"));
    subtitleLabel->setWordWrap(true);
    outer->addWidget(subtitleLabel);

    m_notice = new QFrame(this);
    m_notice->setObjectName(QStringLiteral("Notice"));
    auto* noticeLayout = new QHBoxLayout(m_notice);
    noticeLayout->setContentsMargins(12, 8, 12, 8);
    m_noticeLabel = new QLabel(m_notice);
    m_noticeLabel->setWordWrap(true);
    m_noticeLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    noticeLayout->addWidget(m_noticeLabel);
    m_notice->hide();
    outer->addWidget(m_notice);

    m_scroll = new QScrollArea(this);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);
    m_scroll->viewport()->setAutoFillBackground(false);

    m_body = new QWidget();
    m_body->setAutoFillBackground(false);
    m_content = new QVBoxLayout(m_body);
    m_content->setContentsMargins(0, 4, 0, 0);
    m_content->setSpacing(14);
    m_scroll->setWidget(m_body);
    outer->addWidget(m_scroll, 1);
}

void SectionPage::setNotice(const QString& text, NoticeKind kind) {
    const char* name = "info";
    if (kind == NoticeKind::Warning) {
        name = "warning";
    } else if (kind == NoticeKind::Error) {
        name = "error";
    }
    m_noticeLabel->setText(text);
    const QString kindName = QString::fromLatin1(name);
    if (m_notice->property("kind").toString() != kindName) {
        m_notice->setProperty("kind", kindName);
        m_notice->style()->unpolish(m_notice);
        m_notice->style()->polish(m_notice);
    }
    m_notice->setVisible(!text.isEmpty());
}

void SectionPage::clearNotice() {
    m_noticeLabel->clear();
    m_notice->hide();
}

QString SectionPage::noticeText() const {
    return m_notice->isHidden() ? QString() : m_noticeLabel->text();
}

void SectionPage::setContentEnabled(bool enabled) {
    m_body->setEnabled(enabled);
}

} // namespace scrism
