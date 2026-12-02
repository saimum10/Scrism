#pragma once

#include "SectionPage.h"
#include "core/Logger.h"

class QComboBox;
class QPlainTextEdit;

namespace scrism {

class Theme;

class LogPage : public SectionPage {
    Q_OBJECT
public:
    LogPage(Logger& logger, const Theme& theme, QWidget* parent = nullptr);

    // Entries that arrived while the page was hidden are added when it is shown.
    bool isStale() const { return m_stale; }

signals:
    // The user pressed "Copy report": the main window builds and copies the report.
    void reportRequested();

public slots:
    void rebuild();

protected:
    bool event(QEvent* event) override;

private slots:
    void append(const scrism::LogEntry& entry);

private:
    bool passesFilter(const LogEntry& entry) const;
    void write(const LogEntry& entry);

    Logger& m_logger;
    const Theme& m_theme;
    QComboBox* m_filter;
    QPlainTextEdit* m_view;
    bool m_stale = false;
};

} // namespace scrism
