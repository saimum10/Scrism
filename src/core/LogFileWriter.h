#pragma once

#include "Logger.h"

#include <QFile>
#include <QObject>

namespace scrism {

// Lives in the logger's worker thread; only Logger talks to it.
class LogFileWriter : public QObject {
    Q_OBJECT
public:
    LogFileWriter(const QString& directory, qint64 maxBytes, int keepFiles);

public slots:
    bool open();
    void write(const scrism::LogEntry& entry);
    void setKeepFiles(int count);
    void close();

private:
    void rotate();
    QString archivePath(int index) const;

    QString m_directory;
    QString m_basePath;
    qint64 m_maxBytes;
    int m_keepFiles;
    QFile m_file;
};

} // namespace scrism
