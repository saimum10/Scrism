#include "Sidebar.h"

#include "Icons.h"
#include "Theme.h"

#include <QButtonGroup>
#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

namespace scrism {

Sidebar::Sidebar(const QList<Item>& items, const QString& version, const Theme& theme,
                 QWidget* parent)
    : QWidget(parent), m_items(items), m_theme(theme) {
    setObjectName(QStringLiteral("Sidebar"));
    setAttribute(Qt::WA_StyledBackground, true);
    setFixedWidth(kWideWidth);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 18, 12, 12);
    layout->setSpacing(4);

    m_header = new QWidget(this);
    auto* headerLayout = new QHBoxLayout(m_header);
    headerLayout->setContentsMargins(8, 0, 0, 14);
    headerLayout->setSpacing(8);
    auto* logo = new QLabel(m_header);
    logo->setObjectName(QStringLiteral("AppLogo"));
    logo->setFixedSize(30, 30);
    logo->setPixmap(icons::appIcon().pixmap(QSize(30, 30)));
    headerLayout->addWidget(logo);
    m_name = new QLabel(tr("Scrism"), m_header);
    m_name->setObjectName(QStringLiteral("AppName"));
    headerLayout->addWidget(m_name);
    headerLayout->addStretch(1);
    layout->addWidget(m_header);

    m_group = new QButtonGroup(this);
    m_group->setExclusive(true);
    for (int i = 0; i < m_items.size(); ++i) {
        auto* button = new QPushButton(m_items[i].text, this);
        button->setObjectName(QStringLiteral("NavButton"));
        button->setCheckable(true);
        button->setIconSize(QSize(18, 18));
        button->setCursor(Qt::PointingHandCursor);
        button->setAccessibleName(m_items[i].text);
        button->installEventFilter(this);

        // The indicator dot sits on the button, at its right edge.
        auto* dotLayout = new QHBoxLayout(button);
        dotLayout->setContentsMargins(0, 0, 12, 0);
        auto* dot = new StatusDot(button);
        dot->hide();
        dotLayout->addStretch(1);
        dotLayout->addWidget(dot);
        m_dots.append(dot);

        m_group->addButton(button, i);
        m_buttons.append(button);
        layout->addWidget(button);
    }
    layout->addStretch(1);

    m_author = new QLabel(QStringLiteral("Saimum"), this);
    m_author->setObjectName(QStringLiteral("SidebarAuthor"));
    m_author->setContentsMargins(8, 0, 0, 0);
    layout->addWidget(m_author);

    m_version = new QLabel(tr("Version %1").arg(version), this);
    m_version->setObjectName(QStringLiteral("Muted"));
    m_version->setContentsMargins(8, 0, 0, 0);
    layout->addWidget(m_version);

    connect(m_group, &QButtonGroup::idClicked, this, &Sidebar::currentChanged);
    connect(&m_theme, &Theme::changed, this, &Sidebar::retint);
    retint();
}

void Sidebar::retint() {
    const auto& colors = m_theme.colors();
    for (int i = 0; i < m_buttons.size(); ++i) {
        m_buttons[i]->setIcon(icons::load(m_items[i].icon, colors.sidebarText, colors.accent));
    }
}

int Sidebar::currentIndex() const {
    return m_group->checkedId();
}

void Sidebar::setCurrentIndex(int index) {
    if (index < 0 || index >= m_buttons.size()) {
        return;
    }
    m_buttons[index]->setChecked(true);
}

void Sidebar::setCompact(bool compact) {
    if (m_compact == compact) {
        return;
    }
    m_compact = compact;
    setFixedWidth(compact ? kCompactWidth : kWideWidth);
    m_name->setVisible(!compact);
    m_author->setVisible(!compact);
    m_version->setVisible(!compact);
    layout()->setContentsMargins(compact ? 8 : 12, 18, compact ? 8 : 12, 12);
    // The 30 px logo sits in the middle of the 44 px that are left in the compact bar.
    m_header->layout()->setContentsMargins(compact ? 7 : 8, 0, 0, 14);
    setProperty("compact", compact);
    for (int i = 0; i < m_buttons.size(); ++i) {
        QPushButton* button = m_buttons[i];
        button->setText(compact ? QString() : m_items[i].text);
        button->setToolTip(compact ? m_items[i].text : QString());
        button->setProperty("compact", compact);
        // In the compact bar the dot moves to the top right corner of the icon.
        auto* dotLayout = qobject_cast<QHBoxLayout*>(button->layout());
        if (dotLayout) {
            dotLayout->setContentsMargins(0, compact ? 5 : 0, compact ? 7 : 12, 0);
            dotLayout->setAlignment(m_dots[i], compact ? Qt::AlignTop : Qt::Alignment());
        }
        style()->unpolish(button);
        style()->polish(button);
    }
    style()->unpolish(this);
    style()->polish(this);
}

void Sidebar::setIndicator(int index, StatusDot::Kind kind, const QString& toolTip) {
    if (index < 0 || index >= m_dots.size()) {
        return;
    }
    StatusDot* dot = m_dots[index];
    dot->setKind(kind);
    dot->setVisible(kind != StatusDot::Kind::None);
    // The tooltip of the button: its name (compact bar) and what the dot says.
    QString tip;
    if (m_compact) {
        tip = m_items[index].text;
    }
    if (kind != StatusDot::Kind::None && !toolTip.isEmpty()) {
        tip += (tip.isEmpty() ? QString() : QStringLiteral(": ")) + toolTip;
    }
    m_buttons[index]->setToolTip(tip);
}

StatusDot::Kind Sidebar::indicator(int index) const {
    if (index < 0 || index >= m_dots.size()) {
        return StatusDot::Kind::None;
    }
    return m_dots[index]->isVisibleTo(this) ? m_dots[index]->kind() : StatusDot::Kind::None;
}

void Sidebar::moveSelection(int step) {
    const int current = currentIndex();
    const int next = qBound(0, (current < 0 ? 0 : current) + step, int(m_buttons.size()) - 1);
    if (next == current) {
        return;
    }
    setCurrentIndex(next);
    m_buttons[next]->setFocus(Qt::TabFocusReason);
    emit currentChanged(next);
}

bool Sidebar::eventFilter(QObject* watched, QEvent* event) {
    // Up and Down move through the items with the keyboard, Home and End jump to the ends.
    if (event->type() == QEvent::KeyPress && m_buttons.contains(qobject_cast<QPushButton*>(watched))) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (key->modifiers() == Qt::NoModifier) {
            switch (key->key()) {
                case Qt::Key_Down:
                    moveSelection(1);
                    return true;
                case Qt::Key_Up:
                    moveSelection(-1);
                    return true;
                case Qt::Key_Home:
                    moveSelection(-int(m_buttons.size()));
                    return true;
                case Qt::Key_End:
                    moveSelection(int(m_buttons.size()));
                    return true;
                default:
                    break;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace scrism
