#pragma once

#include "V4l2Probe.h"

#include <QObject>
#include <QProcess>
#include <QString>

namespace scrism {

// Loads the v4l2loopback module with "pkexec modprobe", which asks the user for a
// password in the system's own dialog. Scrism never sees the password and never runs
// anything as root itself. The call is asynchronous; the UI asks for confirmation before
// it calls start().
class V4l2ModuleLoader : public QObject {
    Q_OBJECT
public:
    struct Result {
        bool ok = false;
        bool cancelled = false; // the password dialog was dismissed
        Guidance guidance;      // empty when ok
        QString output;         // what modprobe / pkexec printed
    };

    explicit V4l2ModuleLoader(QObject* parent = nullptr);
    ~V4l2ModuleLoader() override;

    // pkexec: found in PATH and /usr/bin by default. Tests point it at a stand-in.
    void setProgram(const QString& program) { m_program = program; }
    QString program() const { return m_program; }
    bool available() const { return !m_program.isEmpty(); }
    bool busy() const { return m_process != nullptr; }

    // Loads the module with video number videoNumber. Returns false when it is already
    // running or pkexec is missing (why then says what to do).
    bool start(int videoNumber, bool secureBoot, Guidance* why = nullptr);

signals:
    void finished(const scrism::V4l2ModuleLoader::Result& result);

private:
    void onFinished(int exitCode, QProcess::ExitStatus status);
    void onError(QProcess::ProcessError error);
    void complete(const Result& result);

    QString m_program;
    QProcess* m_process = nullptr;
    bool m_secureBoot = false;
    bool m_failedToStart = false;
};

} // namespace scrism

Q_DECLARE_METATYPE(scrism::V4l2ModuleLoader::Result)
