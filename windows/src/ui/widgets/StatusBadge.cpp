#include "StatusBadge.h"

#include <QStyle>

namespace scrism {

StatusBadge::StatusBadge(QWidget* parent) : QLabel(parent) {
    setObjectName(QStringLiteral("Badge"));
    setAlignment(Qt::AlignCenter);
    setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    setStatus(QString(), Kind::Neutral);
}

void StatusBadge::setStatus(const QString& text, Kind kind) {
    setText(text);
    const char* name = "neutral";
    switch (kind) {
        case Kind::Ok:
            name = "ok";
            break;
        case Kind::Warning:
            name = "warning";
            break;
        case Kind::Error:
            name = "error";
            break;
        case Kind::Neutral:
            break;
    }
    // Re-applying the style sheet is the expensive part; skip it when nothing changed.
    const QString kindName = QString::fromLatin1(name);
    if (property("kind").toString() == kindName) {
        return;
    }
    setProperty("kind", kindName);
    style()->unpolish(this);
    style()->polish(this);
}

} // namespace scrism
