#pragma once

#include "core/Settings.h"

#include <QColor>
#include <QObject>
#include <QPalette>

class QApplication;

namespace scrism {

// Applies the Fusion style with a light or dark palette and one accent color.
class Theme : public QObject {
    Q_OBJECT
public:
    struct Colors {
        QColor window, card, text, muted, border, accent;
        QColor sidebar, sidebarText, hover, selected;
        QColor ok, warning, error;
    };

    explicit Theme(QApplication& app, QObject* parent = nullptr);

    void setMode(ThemeMode mode);
    ThemeMode mode() const { return m_mode; }
    bool isDark() const { return m_dark; }
    const Colors& colors() const { return m_colors; }

    static Colors lightColors();
    static Colors darkColors();

signals:
    void changed();

private:
    bool systemPrefersDark() const;
    void apply();
    QString styleSheet() const;

    QApplication& m_app;
    QPalette m_systemPalette;
    mutable QString m_template; // theme.qss, read once
    bool m_applied = false; // apply() has run at least once
    bool m_appliedDark = false;
    ThemeMode m_mode = ThemeMode::System;
    bool m_dark = false;
    Colors m_colors;
};

} // namespace scrism
