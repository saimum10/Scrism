#pragma once

#include <QDateTime>
#include <QList>
#include <QMetaType>
#include <QMutex>
#include <QObject>
#include <QString>
#include <atomic>
#include <memory>

class QThread;

namespace scrism {

enum class LogLevel { Debug = 0, Info = 1, Warning = 2, Error = 3 };

QString logLevelName(LogLevel level);
LogLevel parseLogLevel(const QString& text, LogLevel fallback);

struct LogEntry {
    QDateTime time;
    LogLevel level = LogLevel::Info;
    QString category;
    QString message;

    QString formatted() const;
};

class LogFileWriter;

// Thread-safe logger. log() can be called from any thread; it records the entry
// in a bounded in-memory history (for the Logs page) and hands it to a worker
// thread that appends it to <log dir>/scrism.log, so the UI thread never waits
// for disk I/O.
class Logger : public QObject {
    Q_OBJECT
public:
    struct Options {
        QString directory; // empty: keep history in memory only
        LogLevel level = LogLevel::Info;
        qint64 maxFileBytes = 1024 * 1024;
        int keepFiles = 3; // current file plus archives
        bool echoToStderr = false;
    };

    explicit Logger(QObject* parent = nullptr);
    ~Logger() override;

    // The logger that receives free-function log calls (the first one created).
    static Logger* instance();

    // Returns false if the log file could not be opened. Logging keeps working
    // in memory in that case.
    bool start(const Options& options);
    void stop();

    void setLevel(LogLevel level);
    LogLevel level() const;
    void setKeepFiles(int count);

    void log(LogLevel level, const QString& category, const QString& message);

    QList<LogEntry> recent() const;
    void clearRecent();
    QString filePath() const { return m_filePath; }

signals:
    void entryAdded(const scrism::LogEntry& entry);

private:
    mutable QMutex m_mutex;
    QList<LogEntry> m_recent;
    std::atomic<int> m_level{static_cast<int>(LogLevel::Info)};
    bool m_echo = false;
    QString m_filePath;
    std::unique_ptr<QThread> m_thread;
    std::unique_ptr<LogFileWriter> m_writer;
    LogFileWriter* m_activeWriter = nullptr; // guarded by m_mutex
};

void log(LogLevel level, const QString& category, const QString& message);
inline void logDebug(const QString& category, const QString& message) {
    log(LogLevel::Debug, category, message);
}
inline void logInfo(const QString& category, const QString& message) {
    log(LogLevel::Info, category, message);
}
inline void logWarn(const QString& category, const QString& message) {
    log(LogLevel::Warning, category, message);
}
inline void logError(const QString& category, const QString& message) {
    log(LogLevel::Error, category, message);
}

// Routes qDebug/qWarning/... into the Logger.
void installQtMessageHandler();
void removeQtMessageHandler();

} // namespace scrism

Q_DECLARE_METATYPE(scrism::LogEntry)
