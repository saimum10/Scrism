#include "ProblemBanner.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

namespace scrism {

ProblemBanner::ProblemBanner(QWidget* parent) : QFrame(parent) {
    setObjectName(QStringLiteral("Problem"));
    auto* outer = new QHBoxLayout(this);
    outer->setContentsMargins(14, 10, 10, 10);
    outer->setSpacing(10);

    auto* text = new QVBoxLayout();
    text->setSpacing(2);
    m_title = new QLabel(this);
    m_title->setObjectName(QStringLiteral("ProblemTitle"));
    m_title->setWordWrap(true);
    m_title->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_detail = new QLabel(this);
    m_detail->setWordWrap(true);
    m_detail->setTextInteractionFlags(Qt::TextSelectableByMouse);
    text->addWidget(m_title);
    text->addWidget(m_detail);
    outer->addLayout(text, 1);

    m_action = new QPushButton(this);
    m_action->setObjectName(QStringLiteral("ProblemAction"));
    m_copy = new QPushButton(tr("Copy report"), this);
    m_copy->setObjectName(QStringLiteral("ProblemCopy"));
    m_copy->setToolTip(tr("Copy a report with version, system and the latest log lines"));
    m_close = new QPushButton(QStringLiteral("\u2715"), this);
    m_close->setObjectName(QStringLiteral("ProblemClose"));
    m_close->setToolTip(tr("Dismiss"));
    m_close->setAccessibleName(tr("Dismiss"));
    m_close->setFlat(true);
    m_close->setFixedWidth(30);
    for (QPushButton* b : {m_action, m_copy, m_close}) {
        b->setCursor(Qt::PointingHandCursor);
        b->setFocusPolicy(Qt::TabFocus);
    }
    outer->addWidget(m_action, 0, Qt::AlignTop);
    outer->addWidget(m_copy, 0, Qt::AlignTop);
    outer->addWidget(m_close, 0, Qt::AlignTop);

    connect(m_action, &QPushButton::clicked, this, &ProblemBanner::actionRequested);
    connect(m_copy, &QPushButton::clicked, this, &ProblemBanner::copyReportRequested);
    connect(m_close, &QPushButton::clicked, this, &ProblemBanner::dismiss);
    hide();
}

void ProblemBanner::showProblem(const QString& title, const QString& detail, Kind kind,
                                const QString& actionText) {
    m_title->setText(title);
    m_detail->setText(detail);
    m_detail->setVisible(!detail.isEmpty());
    m_action->setText(actionText);
    m_action->setVisible(!actionText.isEmpty());
    const QString name = kind == Kind::Error ? QStringLiteral("error") : QStringLiteral("warning");
    if (property("kind").toString() != name) {
        setProperty("kind", name);
        style()->unpolish(this);
        style()->polish(this);
    }
    show();
}

void ProblemBanner::dismiss() {
    if (isHidden()) {
        return;
    }
    hide();
    emit dismissed();
}

QString ProblemBanner::title() const {
    return isHidden() ? QString() : m_title->text();
}

QString ProblemBanner::detail() const {
    return isHidden() ? QString() : m_detail->text();
}

} // namespace scrism
