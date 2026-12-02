#include "LogPage.h"

#include "ui/Theme.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QUrl>

namespace scrism {

LogPage::LogPage(Logger& logger, const Theme& theme, QWidget* parent)
    : SectionPage(tr("Logs"), tr("Application events and warnings."), parent), m_logger(logger),
      m_theme(theme) {
    auto* toolbar = new QHBoxLayout();
    toolbar->addWidget(new QLabel(tr("Show")));
    m_filter = new QComboBox();
    m_filter->addItem(tr("Everything"), static_cast<int>(LogLevel::Debug));
    m_filter->addItem(tr("Info and above"), static_cast<int>(LogLevel::Info));
    m_filter->addItem(tr("Warnings and errors"), static_cast<int>(LogLevel::Warning));
    m_filter->addItem(tr("Errors only"), static_cast<int>(LogLevel::Error));
    m_filter->setCurrentIndex(1);
    toolbar->addWidget(m_filter);
    toolbar->addStretch(1);

    auto* copy = new QPushButton(tr("Copy"));
    auto* clear = new QPushButton(tr("Clear view"));
    auto* report = new QPushButton(tr("Copy report"));
    report->setToolTip(tr("Copy version, system information and the latest log lines, for a bug report"));
    auto* open = new QPushButton(tr("Open log folder"));
    open->setEnabled(!m_logger.filePath().isEmpty());
    toolbar->addWidget(copy);
    toolbar->addWidget(report);
    toolbar->addWidget(clear);
    toolbar->addWidget(open);
    content()->addLayout(toolbar);

    m_view = new QPlainTextEdit();
    m_view->setObjectName(QStringLiteral("LogView"));
    m_view->setReadOnly(true);
    m_view->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_view->setMaximumBlockCount(5000);
    content()->addWidget(m_view, 1);

    connect(m_filter, &QComboBox::currentIndexChanged, this, &LogPage::rebuild);
    connect(&m_logger, &Logger::entryAdded, this, &LogPage::append);
    connect(&m_theme, &Theme::changed, this, &LogPage::rebuild);
    connect(copy, &QPushButton::clicked, this,
            [this] { QApplication::clipboard()->setText(m_view->toPlainText()); });
    connect(report, &QPushButton::clicked, this, &LogPage::reportRequested);
    connect(clear, &QPushButton::clicked, this, [this] {
        m_logger.clearRecent();
        m_view->clear();
    });
    connect(open, &QPushButton::clicked, this, [this] {
        const QString dir = QFileInfo(m_logger.filePath()).absolutePath();
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    });

    rebuild();
}

bool LogPage::passesFilter(const LogEntry& entry) const {
    return static_cast<int>(entry.level) >= m_filter->currentData().toInt();
}

void LogPage::write(const LogEntry& entry) {
    QTextCharFormat format;
    switch (entry.level) {
        case LogLevel::Error:
            format.setForeground(m_theme.colors().error);
            break;
        case LogLevel::Warning:
            format.setForeground(m_theme.colors().warning);
            break;
        case LogLevel::Debug:
            format.setForeground(m_theme.colors().muted);
            break;
        case LogLevel::Info:
            break;
    }
    QTextCursor cursor(m_view->document());
    cursor.movePosition(QTextCursor::End);
    if (!m_view->document()->isEmpty()) {
        cursor.insertBlock();
    }
    cursor.insertText(entry.formatted(), format);
}

// A hidden page does not format text nobody sees; rebuild() catches up when it is shown.
void LogPage::append(const LogEntry& entry) {
    if (isHidden()) {
        m_stale = true;
        return;
    }
    if (!passesFilter(entry)) {
        return;
    }
    QScrollBar* bar = m_view->verticalScrollBar();
    const bool follow = bar->value() >= bar->maximum() - 2;
    write(entry);
    if (follow) {
        bar->setValue(bar->maximum());
    }
}

bool LogPage::event(QEvent* e) {
    const bool handled = SectionPage::event(e);
    if ((e->type() == QEvent::Show || e->type() == QEvent::ShowToParent) && m_stale) {
        rebuild();
    }
    return handled;
}

void LogPage::rebuild() {
    m_stale = false;
    m_view->clear();
    for (const LogEntry& entry : m_logger.recent()) {
        if (passesFilter(entry)) {
            write(entry);
        }
    }
    QScrollBar* bar = m_view->verticalScrollBar();
    bar->setValue(bar->maximum());
}

} // namespace scrism
