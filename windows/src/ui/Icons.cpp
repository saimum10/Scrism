#include "Icons.h"

#include "Resources.h"

#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QSvgRenderer>

namespace scrism::icons {

namespace {

constexpr int kRenderSize = 64;

QPixmap render(const QString& name, const QColor& color) {
    scrismInitResources();
    QSvgRenderer renderer(QStringLiteral(":/icons/%1.svg").arg(name));
    QImage image(kRenderSize, kRenderSize, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        renderer.render(&painter, QRectF(0, 0, kRenderSize, kRenderSize));
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(image.rect(), color);
    }
    return QPixmap::fromImage(image);
}

} // namespace

QIcon load(const QString& name, const QColor& offColor, const QColor& onColor) {
    QIcon icon;
    icon.addPixmap(render(name, offColor), QIcon::Normal, QIcon::Off);
    const QColor on = onColor.isValid() ? onColor : offColor;
    icon.addPixmap(render(name, on), QIcon::Normal, QIcon::On);
    QColor disabled = offColor;
    disabled.setAlphaF(0.4);
    icon.addPixmap(render(name, disabled), QIcon::Disabled, QIcon::Off);
    return icon;
}

QIcon appIcon() {
    scrismInitResources();
    static const int kSizes[] = {16, 22, 24, 32, 48, 64, 96, 128, 192, 256, 512};
    // Real pixmaps, not lazily loaded files: the window system gets the icon as raw pixels
    // (_NET_WM_ICON on X11), so every size has to be loaded and known to the icon up front.
    QIcon icon;
    for (int size : kSizes) {
        const QPixmap pixmap(QStringLiteral(":/icons/app/scrism-%1.png").arg(size));
        if (!pixmap.isNull()) {
            icon.addPixmap(pixmap);
        }
    }
    return icon;
}

} // namespace scrism::icons
