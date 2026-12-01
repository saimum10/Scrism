#include "Theme.h"

#include "Resources.h"

#include <QApplication>
#include <QFile>
#include <QGuiApplication>
#include <QStyleHints>

namespace scrism {

namespace {

QString css(const QColor& c) {
    if (c.alpha() == 255) {
        return c.name(QColor::HexRgb);
    }
    return QStringLiteral("rgba(%1, %2, %3, %4)")
        .arg(c.red())
        .arg(c.green())
        .arg(c.blue())
        .arg(c.alpha());
}

QColor withAlpha(QColor c, int alpha) {
    c.setAlpha(alpha);
    return c;
}

} // namespace

Theme::Colors Theme::lightColors() {
    Colors c;
    c.window = "#f4f5f7";
    c.card = "#ffffff";
    c.text = "#1f2328";
    c.muted = "#5b6570";
    c.border = "#d5d9df";
    c.accent = "#2c6bd6";
    c.sidebar = "#eceef2";
    c.sidebarText = "#2b3138";
    c.hover = "#dfe3ea";
    c.selected = "#d6e2f7";
    c.ok = "#23824a";
    c.warning = "#9a6700";
    c.error = "#c43232";
    return c;
}

Theme::Colors Theme::darkColors() {
    Colors c;
    c.window = "#1c1e22";
    c.card = "#25282d";
    c.text = "#e4e7eb";
    c.muted = "#98a1ab";
    c.border = "#383c43";
    c.accent = "#6aa0f5";
    c.sidebar = "#17191c";
    c.sidebarText = "#d3d8de";
    c.hover = "#262a30";
    c.selected = "#27364f";
    c.ok = "#4cc27f";
    c.warning = "#e0a93b";
    c.error = "#f07272";
    return c;
}

Theme::Theme(QApplication& app, QObject* parent)
    : QObject(parent), m_app(app), m_systemPalette(app.palette()) {
    scrismInitResources();
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
        if (m_mode == ThemeMode::System) {
            apply();
        }
    });
#endif
}

void Theme::setMode(ThemeMode mode) {
    m_mode = mode;
    apply();
}

bool Theme::systemPrefersDark() const {
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    const Qt::ColorScheme scheme = QGuiApplication::styleHints()->colorScheme();
    if (scheme != Qt::ColorScheme::Unknown) {
        return scheme == Qt::ColorScheme::Dark;
    }
#endif
    return m_systemPalette.color(QPalette::Window).lightness() < 128;
}

void Theme::apply() {
    switch (m_mode) {
        case ThemeMode::Light:
            m_dark = false;
            break;
        case ThemeMode::Dark:
            m_dark = true;
            break;
        case ThemeMode::System:
            m_dark = systemPrefersDark();
            break;
    }
    // Setting the palette and the style sheet restyles every widget of the application.
    // When the light/dark choice did not change there is nothing to do.
    if (m_applied && m_dark == m_appliedDark) {
        return;
    }
    m_applied = true;
    m_appliedDark = m_dark;
    m_colors = m_dark ? darkColors() : lightColors();

    QPalette p;
    p.setColor(QPalette::Window, m_colors.window);
    p.setColor(QPalette::WindowText, m_colors.text);
    p.setColor(QPalette::Base, m_colors.card);
    p.setColor(QPalette::AlternateBase, m_colors.window);
    p.setColor(QPalette::Text, m_colors.text);
    p.setColor(QPalette::Button, m_colors.window);
    p.setColor(QPalette::ButtonText, m_colors.text);
    p.setColor(QPalette::ToolTipBase, m_colors.card);
    p.setColor(QPalette::ToolTipText, m_colors.text);
    p.setColor(QPalette::PlaceholderText, m_colors.muted);
    p.setColor(QPalette::Highlight, m_colors.accent);
    p.setColor(QPalette::HighlightedText, m_dark ? QColor("#101215") : QColor("#ffffff"));
    p.setColor(QPalette::Link, m_colors.accent);
    p.setColor(QPalette::Disabled, QPalette::WindowText, m_colors.muted);
    p.setColor(QPalette::Disabled, QPalette::Text, m_colors.muted);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, m_colors.muted);

    m_app.setPalette(p);
    m_app.setStyleSheet(styleSheet());
    emit changed();
}

QString Theme::styleSheet() const {
    if (m_template.isEmpty()) {
        QFile file(QStringLiteral(":/theme/theme.qss"));
        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }
        m_template = QString::fromUtf8(file.readAll());
    }
    QString sheet = m_template;

    const Colors& c = m_colors;
    const QList<QPair<QString, QString>> tokens = {
        {"@accentHover", css(m_dark ? c.accent.lighter(112) : c.accent.darker(112))},
        {"@accent", css(c.accent)},
        {"@onAccent", m_dark ? QStringLiteral("#101215") : QStringLiteral("#ffffff")},
        {"@text", css(c.text)},
        {"@sidebarText", css(c.sidebarText)},
        {"@sidebar", css(c.sidebar)},
        {"@selected", css(c.selected)},
        {"@hover", css(c.hover)},
        {"@muted", css(c.muted)},
        {"@border", css(c.border)},
        {"@card", css(c.card)},
        {"@noticeInfo", css(withAlpha(c.accent, 28))},
        {"@noticeWarning", css(withAlpha(c.warning, 32))},
        {"@noticeError", css(withAlpha(c.error, 32))},
        {"@badgeNeutral", css(withAlpha(c.muted, 36))},
        {"@badgeOk", css(withAlpha(c.ok, 36))},
        {"@badgeWarning", css(withAlpha(c.warning, 36))},
        {"@badgeError", css(withAlpha(c.error, 36))},
        {"@ok", css(c.ok)},
        {"@warning", css(c.warning)},
        {"@error", css(c.error)},
    };
    // Replace in the listed order: longer names that share a prefix come first.
    for (const auto& [token, value] : tokens) {
        sheet.replace(token, value);
    }
    return sheet;
}

} // namespace scrism
