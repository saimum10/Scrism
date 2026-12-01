#pragma once

#include <QColor>
#include <QWidget>

namespace scrism {

// A small filled circle that shows a state at a glance: grey (idle), green (ok), amber
// (busy or needs attention), red (error). It never animates. The colors come from the
// style sheet (qproperty-okColor and friends), so they follow the theme.
class StatusDot : public QWidget {
    Q_OBJECT
    Q_PROPERTY(QColor idleColor READ idleColor WRITE setIdleColor)
    Q_PROPERTY(QColor okColor READ okColor WRITE setOkColor)
    Q_PROPERTY(QColor busyColor READ busyColor WRITE setBusyColor)
    Q_PROPERTY(QColor errorColor READ errorColor WRITE setErrorColor)
public:
    enum class Kind { None, Idle, Ok, Busy, Error };

    explicit StatusDot(QWidget* parent = nullptr);

    void setKind(Kind kind);
    Kind kind() const { return m_kind; }
    // The color the dot is drawn with now; transparent for None.
    QColor currentColor() const;

    QColor idleColor() const { return m_idle; }
    QColor okColor() const { return m_ok; }
    QColor busyColor() const { return m_busy; }
    QColor errorColor() const { return m_error; }
    void setIdleColor(const QColor& c);
    void setOkColor(const QColor& c);
    void setBusyColor(const QColor& c);
    void setErrorColor(const QColor& c);

    QSize sizeHint() const override { return {10, 10}; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    Kind m_kind = Kind::None;
    QColor m_idle{QStringLiteral("#98a1ab")};
    QColor m_ok{QStringLiteral("#23824a")};
    QColor m_busy{QStringLiteral("#9a6700")};
    QColor m_error{QStringLiteral("#c43232")};
};

} // namespace scrism
