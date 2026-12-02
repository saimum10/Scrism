#pragma once

#include <QListWidget>

namespace scrism {

class DeviceManager;

// The list of detected devices. It follows the DeviceManager and writes the
// user's choice back to it, so several lists on different pages always agree.
class DeviceList : public QListWidget {
    Q_OBJECT
public:
    explicit DeviceList(DeviceManager& manager, QWidget* parent = nullptr);

    QString currentSerial() const;
    // The text shown when the list is empty (depends on the adb server state).
    QString emptyText() const;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void rebuild();
    void syncSelection();

    DeviceManager& m_manager;
    bool m_syncing = false;
};

} // namespace scrism
