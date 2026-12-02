#pragma once

#include <QWidget>

class QFrame;
class QLabel;
class QScrollArea;
class QVBoxLayout;

namespace scrism {

// Common frame of every page: title, one-line description, an optional notice
// banner and a scrollable content area.
class SectionPage : public QWidget {
    Q_OBJECT
public:
    enum class NoticeKind { Info, Warning, Error };

    SectionPage(const QString& title, const QString& subtitle, QWidget* parent = nullptr);

    void setNotice(const QString& text, NoticeKind kind = NoticeKind::Info);
    void clearNotice();
    QString noticeText() const;

protected:
    QVBoxLayout* content() const { return m_content; }
    // Greys out everything in the content area (used by pages that are not active yet).
    void setContentEnabled(bool enabled);

private:
    QFrame* m_notice;
    QLabel* m_noticeLabel;
    QScrollArea* m_scroll;
    QWidget* m_body;
    QVBoxLayout* m_content;
};

} // namespace scrism
