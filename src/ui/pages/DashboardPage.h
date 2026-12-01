#pragma once

#include "SectionPage.h"
#include "core/AppPaths.h"
#include "core/Diagnostics.h"
#include "core/ResourceMeter.h"

#include <QList>
#include <functional>

class QGridLayout;
class QLabel;

namespace scrism {

class Card;
class CameraSession;
class DeviceManager;
class ScreenSession;
class ScrcpyEnvironment;
class V4l2Monitor;
class WebcamSession;

class DashboardPage : public SectionPage {
    Q_OBJECT
public:
    DashboardPage(const AppPaths& paths, const SystemInfo& info, DeviceManager& devices,
                  ScrcpyEnvironment& scrcpy, ScreenSession& screen, CameraSession& camera, WebcamSession& webcam,
                  V4l2Monitor& v4l2, QWidget* parent = nullptr);

    // 1 or 2 columns of cards; follows the width of the page.
    int columns() const { return m_columns; }
    // Shown width (in pixels) from which the cards use two columns.
    static constexpr int kTwoColumnsFrom = 760;

protected:
    bool event(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void updateNotice();
    void reflow(int columns);
    void requestRefresh();
    void updateResources();

    DeviceManager& m_devices;
    QString m_baseNotice;
    NoticeKind m_baseKind = NoticeKind::Info;

    QGridLayout* m_grid = nullptr;
    QList<Card*> m_cards; // devices, connection, sessions, device, system
    int m_columns = 0;

    // While the page is not shown nothing is redrawn; it catches up when it is shown.
    std::function<void()> m_refreshAll;
    bool m_dirty = false;

    ResourceMeter m_meter;
    QLabel* m_memoryLabel = nullptr;
    QLabel* m_cpuLabel = nullptr;
};

} // namespace scrism
