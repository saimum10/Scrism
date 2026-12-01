#include "Logger.h"

#include "LogFileWriter.h"

#include <QMetaObject>
#include <QThread>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace scrism {

namespace {

constexpr int kRecentLimit = 2000;
std::atomic<Logger*> g_instance{nullptr};

void qtMessageHandler(QtMsgType type, const QMessageLogContext& context, const QString& message) {
    LogLevel level = LogLevel::Info;
    switch (type) {
        case QtDebugMsg:
            level = LogLevel::Debug;
            break;
        case QtInfoMsg:
            level = LogLevel::Info;
            break;
        case QtWarningMsg:
            level = LogLevel::Warning;
            break;
        case QtCriticalMsg:
        case QtFatalMsg:
            level = LogLevel::Error;
            break;
    }
    QString category = QStringLiteral("qt");
    if (context.category && std::strcmp(context.category, "default") != 0) {
        category = QString::fromLatin1(context.category);
    }
    log(level, category, message);
    if (type == QtFatalMsg) {
        std::fprintf(stderr, "fatal: %s\n", qPrintable(message));
        std::abort();
    }
}

} // namespace

QString logLevelName(LogLevel level) {
    switch (level) {
        case LogLevel::Debug:
            return QStringLiteral("DEBUG");
        case LogLevel::Info:
            return QStringLiteral("INFO");
        case LogLevel::Warning:
            return QStringLiteral("WARN");
        case LogLevel::Error:
            return QStringLiteral("ERROR");
    }
    return QStringLiteral("INFO");
}

LogLevel parseLogLevel(const QString& text, LogLevel fallback) {
    const QString t = text.trimmed().toLower();
    if (t == "debug") {
        return LogLevel::Debug;
    }
    if (t == "info") {
        return LogLevel::Info;
    }
    if (t == "warn" || t == "warning") {
        return LogLevel::Warning;
    }
    if (t == "error") {
        return LogLevel::Error;
    }
    return fallback;
}

QString LogEntry::formatted() const {
    return QStringLiteral("%1 [%2] %3: %4")
        .arg(time.toString("yyyy-MM-dd HH:mm:ss.zzz"), logLevelName(level).leftJustified(5),
             category, message);
}

Logger::Logger(QObject* parent) : QObject(parent) {
    qRegisterMetaType<scrism::LogEntry>("scrism::LogEntry");
    Logger* expected = nullptr;
    g_instance.compare_exchange_strong(expected, this);
}

Logger::~Logger() {
    stop();
    Logger* self = this;
    g_instance.compare_exchange_strong(self, nullptr);
}

Logger* Logger::instance() {
    return g_instance.load();
}

bool Logger::start(const Options& options) {
    m_level = static_cast<int>(options.level);
    m_echo = options.echoToStderr;
    if (options.directory.isEmpty() || m_thread) {
        return false;
    }

    auto writer =
        std::make_unique<LogFileWriter>(options.directory, options.maxFileBytes, options.keepFiles);
    auto thread = std::make_unique<QThread>();
    thread->setObjectName(QStringLiteral("scrism-log"));
    writer->moveToThread(thread.get());
    thread->start();

    bool opened = false;
    QMetaObject::invokeMethod(writer.get(), "open", Qt::BlockingQueuedConnection,
                              Q_RETURN_ARG(bool, opened));

    m_filePath = options.directory + "/scrism.log";
    m_thread = std::move(thread);
    m_writer = std::move(writer);
    {
        QMutexLocker lock(&m_mutex);
        m_activeWriter = opened ? m_writer.get() : nullptr;
    }
    return opened;
}

void Logger::stop() {
    if (!m_thread) {
        return;
    }
    {
        QMutexLocker lock(&m_mutex);
        m_activeWriter = nullptr;
    }
    QMetaObject::invokeMethod(m_writer.get(), "close", Qt::BlockingQueuedConnection);
    m_thread->quit();
    m_thread->wait();
    m_writer.reset();
    m_thread.reset();
}

void Logger::setLevel(LogLevel level) {
    m_level = static_cast<int>(level);
}

LogLevel Logger::level() const {
    return static_cast<LogLevel>(m_level.load());
}

void Logger::setKeepFiles(int count) {
    QMutexLocker lock(&m_mutex);
    if (m_activeWriter) {
        QMetaObject::invokeMethod(m_activeWriter, "setKeepFiles", Qt::QueuedConnection,
                                  Q_ARG(int, count));
    }
}

void Logger::log(LogLevel level, const QString& category, const QString& message) {
    if (static_cast<int>(level) < m_level.load(std::memory_order_relaxed)) {
        return;
    }
    const LogEntry entry{QDateTime::currentDateTime(), level, category, message};
    {
        QMutexLocker lock(&m_mutex);
        m_recent.append(entry);
        if (m_recent.size() > kRecentLimit) {
            m_recent.removeFirst();
        }
        if (m_activeWriter) {
            QMetaObject::invokeMethod(m_activeWriter, "write", Qt::QueuedConnection,
                                      Q_ARG(scrism::LogEntry, entry));
        }
    }
    if (m_echo) {
        std::fprintf(stderr, "%s\n", qPrintable(entry.formatted()));
    }
    emit entryAdded(entry);
}

QList<LogEntry> Logger::recent() const {
    QMutexLocker lock(&m_mutex);
    return m_recent;
}

void Logger::clearRecent() {
    QMutexLocker lock(&m_mutex);
    m_recent.clear();
}

void log(LogLevel level, const QString& category, const QString& message) {
    if (Logger* logger = Logger::instance()) {
        logger->log(level, category, message);
        return;
    }
    const LogEntry entry{QDateTime::currentDateTime(), level, category, message};
    std::fprintf(stderr, "%s\n", qPrintable(entry.formatted()));
}

void installQtMessageHandler() {
    qInstallMessageHandler(qtMessageHandler);
}

void removeQtMessageHandler() {
    qInstallMessageHandler(nullptr);
}

} // namespace scrism
