#pragma once

#include "StatusDot.h"

#include <QWidget>

class QLabel;

namespace scrism {

// Three small indicators for the status bar: one dot and one name for each of screen
// mirroring, camera mirroring and the virtual webcam.
class SessionStrip : public QWidget {
    Q_OBJECT
public:
    enum Session { Screen, Camera, Webcam, SessionCount };

    explicit SessionStrip(QWidget* parent = nullptr);

    void setKind(Session session, StatusDot::Kind kind, const QString& toolTip);
    StatusDot::Kind kind(Session session) const;

private:
    StatusDot* m_dots[SessionCount] = {};
    QLabel* m_names[SessionCount] = {};
};

} // namespace scrism
