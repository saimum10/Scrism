#include "LogFileWriter.h"

#include <QDir>
#include <algorithm>

namespace scrism {

LogFileWriter::LogFileWriter(const QString& directory, qint64 maxBytes, int keepFiles)
    : m_directory(directory), m_basePath(QDir(directory).filePath("scrism.log")),
      m_maxBytes(std::max<qint64>(maxBytes, 1024)), m_keepFiles(std::max(keepFiles, 1)) {}

bool LogFileWriter::open() {
    if (m_file.isOpen()) {
        return true;
    }
    QDir().mkpath(m_directory);
    m_file.setFileName(m_basePath);
    return m_file.open(QIODevice::WriteOnly | QIODevice::Append);
}

void LogFileWriter::write(const LogEntry& entry) {
    if (!open()) {
        return;
    }
    const QByteArray line = entry.formatted().toUtf8() + '\n';
    if (m_file.size() > 0 && m_file.size() + line.size() > m_maxBytes) {
        rotate();
        if (!open()) {
            return;
        }
    }
    m_file.write(line);
    m_file.flush();
}

void LogFileWriter::setKeepFiles(int count) {
    m_keepFiles = std::max(count, 1);
}

void LogFileWriter::close() {
    if (m_file.isOpen()) {
        m_file.flush();
        m_file.close();
    }
}

QString LogFileWriter::archivePath(int index) const {
    return m_basePath + "." + QString::number(index);
}

// scrism.log -> scrism.log.1 -> scrism.log.2 ... up to keepFiles - 1 archives.
void LogFileWriter::rotate() {
    m_file.close();
    if (m_keepFiles <= 1) {
        QFile::remove(m_basePath);
        return;
    }
    QFile::remove(archivePath(m_keepFiles - 1));
    for (int i = m_keepFiles - 2; i >= 1; --i) {
        QFile::rename(archivePath(i), archivePath(i + 1));
    }
    QFile::rename(m_basePath, archivePath(1));
}

} // namespace scrism
