#pragma once

#include <QFrame>

class QLabel;

namespace scrism {

// A bordered message box in the style of the page banner, for the result of one
// action (for example "Paired with 192.168.0.5"). Hidden while it has no text.
class NoticeBox : public QFrame {
    Q_OBJECT
public:
    enum class Kind { Info, Ok, Warning, Error };

    explicit NoticeBox(QWidget* parent = nullptr);

    void setNotice(const QString& text, Kind kind = Kind::Info);
    void clearNotice();
    // Empty while the box is hidden.
    QString text() const;

private:
    QLabel* m_label;
};

} // namespace scrism
