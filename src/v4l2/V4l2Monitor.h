#pragma once

#include "V4l2Probe.h"

#include <QObject>

class QThread;

namespace scrism {

// Keeps the latest V4l2Snapshot. Scanning runs in a worker thread (opening device files
// can be slow) and nothing polls: the snapshot changes only when refresh() is called,
// which the Webcam page does when it is shown, after a module was loaded and on request.
class V4l2Monitor : public QObject {
    Q_OBJECT
public:
    explicit V4l2Monitor(QObject* parent = nullptr);
    V4l2Monitor(V4l2Paths paths, V4l2QueryFn query, QObject* parent = nullptr);
    ~V4l2Monitor() override;

    // False until the first scan has finished.
    bool probed() const { return m_probed; }
    bool scanning() const { return m_thread != nullptr; }
    const V4l2Snapshot& snapshot() const { return m_snapshot; }

    // Starts a scan. While one runs, one more is queued, so a request made after a
    // change is never lost.
    void refresh();

signals:
    void changed();

private:
    void onScanFinished();

    V4l2Paths m_paths;
    V4l2QueryFn m_query;
    V4l2Snapshot m_snapshot;
    V4l2Snapshot m_result; // written by the worker, read after it finished
    QThread* m_thread = nullptr;
    bool m_probed = false;
    bool m_again = false;
};

} // namespace scrism
