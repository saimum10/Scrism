#pragma once

#include <QFrame>

class QVBoxLayout;

namespace scrism {

// A titled, bordered panel. Add content to body().
class Card : public QFrame {
    Q_OBJECT
public:
    explicit Card(const QString& title, QWidget* parent = nullptr);
    QVBoxLayout* body() const { return m_body; }

private:
    QVBoxLayout* m_body;
};

} // namespace scrism
