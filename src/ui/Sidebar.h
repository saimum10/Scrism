#pragma once

#include "widgets/StatusDot.h"

#include <QList>
#include <QWidget>

class QButtonGroup;
class QLabel;
class QPushButton;

namespace scrism {

class Theme;

class Sidebar : public QWidget {
    Q_OBJECT
public:
    struct Item {
        QString text;
        QString icon;
    };

    static constexpr int kWideWidth = 208;
    static constexpr int kCompactWidth = 60;

    Sidebar(const QList<Item>& items, const QString& version, const Theme& theme,
            QWidget* parent = nullptr);

    int currentIndex() const;
    void setCurrentIndex(int index);
    int count() const { return m_buttons.size(); }

    // Compact: only the icons, for narrow windows. The names move into the tooltips.
    void setCompact(bool compact);
    bool isCompact() const { return m_compact; }

    // A small dot at the right edge of an item: a session that is running, a problem.
    // StatusDot::Kind::None removes it.
    void setIndicator(int index, StatusDot::Kind kind, const QString& toolTip = QString());
    StatusDot::Kind indicator(int index) const;

signals:
    void currentChanged(int index);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void retint();

private:
    void moveSelection(int step);

    QList<Item> m_items;
    QList<QPushButton*> m_buttons;
    QList<StatusDot*> m_dots;
    QButtonGroup* m_group;
    const Theme& m_theme;
    QLabel* m_name = nullptr;
    QLabel* m_author = nullptr;
    QLabel* m_version = nullptr;
    QWidget* m_header = nullptr;
    bool m_compact = false;
};

} // namespace scrism
