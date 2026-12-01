#pragma once

#include <QFrame>

class QLabel;
class QPushButton;

namespace scrism {

// The bar above the pages that tells the user about a problem until they dismiss it:
// a session that failed, a phone that was unplugged, adb that cannot start, a crash in the
// last run. It shows the three lines every error has (what happened, likely cause, what
// to do), an optional action button, "Copy report" and a close button.
class ProblemBanner : public QFrame {
    Q_OBJECT
public:
    enum class Kind { Warning, Error };

    explicit ProblemBanner(QWidget* parent = nullptr);

    // title: what happened. detail: likely cause and what to do (several lines).
    // actionText: label of the first button, empty for none.
    void showProblem(const QString& title, const QString& detail, Kind kind,
                     const QString& actionText = QString());
    // Hides the bar; emits dismissed() only if it was showing something.
    void dismiss();

    bool isActive() const { return !isHidden(); }
    QString title() const;
    QString detail() const;

signals:
    void actionRequested();
    void copyReportRequested();
    void dismissed();

private:
    QLabel* m_title;
    QLabel* m_detail;
    QPushButton* m_action;
    QPushButton* m_copy;
    QPushButton* m_close;
};

} // namespace scrism
