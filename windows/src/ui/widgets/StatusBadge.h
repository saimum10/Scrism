#pragma once

#include <QLabel>

namespace scrism {

// Small colored label such as "Stopped" or "Writable".
class StatusBadge : public QLabel {
    Q_OBJECT
public:
    enum class Kind { Neutral, Ok, Warning, Error };

    explicit StatusBadge(QWidget* parent = nullptr);
    void setStatus(const QString& text, Kind kind);
};

} // namespace scrism
