#pragma once

#include <QString>
#include <QVector>
#include <QWidget>

namespace scrism {

// Draws a QR code for a text: black modules on a white square with the quiet zone that scanners
// need, whatever the theme is. The code is made by the bundled qrcodegen library. A text that is
// empty or too long for a QR code shows nothing.
class QrCodeView : public QWidget {
    Q_OBJECT
public:
    explicit QrCodeView(QWidget* parent = nullptr);

    void setText(const QString& text);
    QString text() const { return m_text; }

    // Modules on one side of the code (not counting the quiet zone); 0 when nothing is shown.
    int moduleCount() const { return m_size; }
    // True when the module at column x, row y is dark.
    bool isDark(int x, int y) const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QString m_text;
    int m_size = 0;
    QVector<bool> m_modules; // row by row
};

} // namespace scrism
