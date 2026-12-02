#pragma once

#include <QColor>
#include <QIcon>
#include <QString>

namespace scrism::icons {

// Monochrome SVG icons from the resource bundle, tinted with the given colors.
// offColor is used normally, onColor when a checkable button is checked.
QIcon load(const QString& name, const QColor& offColor, const QColor& onColor = QColor());

// The Scrism application icon with all its sizes (16 to 512 pixels). Qt picks the
// size that fits best, so the small sizes stay sharp.
QIcon appIcon();

} // namespace scrism::icons
