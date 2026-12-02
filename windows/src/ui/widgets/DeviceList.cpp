#include "DeviceList.h"

#include "adb/DeviceManager.h"

#include <QPainter>

namespace scrism {

DeviceList::DeviceList(DeviceManager& manager, QWidget* parent)
    : QListWidget(parent), m_manager(manager) {
    setObjectName(QStringLiteral("DeviceList"));
    setSelectionMode(QAbstractItemView::SingleSelection);
    setAlternatingRowColors(false);
    setMinimumHeight(110);
    setUniformItemSizes(false);

    connect(this, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* item) {
        if (m_syncing || !item) {
            return;
        }
        m_manager.select(item->data(Qt::UserRole).toString());
    });
    connect(&m_manager, &DeviceManager::devicesChanged, this, &DeviceList::rebuild);
    connect(&m_manager, &DeviceManager::selectionChanged, this, &DeviceList::syncSelection);
    connect(&m_manager, &DeviceManager::serverStateChanged, this,
            [this] { viewport()->update(); });
    rebuild();
}

QString DeviceList::currentSerial() const {
    const QListWidgetItem* item = currentItem();
    return item ? item->data(Qt::UserRole).toString() : QString();
}

QString DeviceList::emptyText() const {
    switch (m_manager.serverState()) {
        case DeviceManager::ServerState::Starting:
            return tr("Starting the ADB server...");
        case DeviceManager::ServerState::Failed:
            return tr("ADB is not available.");
        case DeviceManager::ServerState::Stopped:
            return tr("ADB is not running.");
        case DeviceManager::ServerState::Running:
            break;
    }
    return tr("No devices detected.\nConnect a phone with USB debugging turned on.");
}

void DeviceList::rebuild() {
    m_syncing = true;
    clear();
    for (const AdbDevice& d : m_manager.devices()) {
        const QString line2 = QStringLiteral("%1  \u00b7  %2  \u00b7  %3")
                                  .arg(d.serial, transportText(d.transport()), stateText(d.state));
        auto* item = new QListWidgetItem(QStringLiteral("%1\n%2").arg(d.fullName(), line2), this);
        item->setData(Qt::UserRole, d.serial);
        const Guidance g = guidanceFor(d.state, d.rawState);
        if (!g.isEmpty()) {
            item->setToolTip(g.text());
        }
    }
    m_syncing = false;
    syncSelection();
    viewport()->update();
}

void DeviceList::syncSelection() {
    m_syncing = true;
    QListWidgetItem* match = nullptr;
    if (m_manager.hasSelection()) {
        for (int i = 0; i < count(); ++i) {
            if (item(i)->data(Qt::UserRole).toString() == m_manager.selectedSerial()) {
                match = item(i);
                break;
            }
        }
    }
    if (match) {
        setCurrentItem(match);
    } else {
        clearSelection();
        setCurrentItem(nullptr);
    }
    m_syncing = false;
}

void DeviceList::paintEvent(QPaintEvent* event) {
    QListWidget::paintEvent(event);
    if (count() == 0) {
        QPainter p(viewport());
        p.setPen(palette().color(QPalette::PlaceholderText));
        p.drawText(viewport()->rect().adjusted(12, 8, -12, -8),
                   Qt::AlignCenter | Qt::TextWordWrap, emptyText());
    }
}

} // namespace scrism
