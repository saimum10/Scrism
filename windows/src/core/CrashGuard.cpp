#include "CrashGuard.h"

#include "ChildRegistry.h"
#include "Logger.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSocketNotifier>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <ctime>
#include <exception>

#ifdef Q_OS_UNIX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __GLIBC__
#include <execinfo.h>
#endif
#endif
#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef NOGDI
#define NOGDI
#endif
#include <windows.h>
#endif

namespace scrism {

#ifdef Q_OS_UNIX

namespace {

// Everything the signal handler touches is plain memory prepared in install(): a signal
// handler must not allocate, lock or use Qt.
constexpr int kPathMax = 600;
char g_prefix[kPathMax]; // "<report folder>/crash-"
char g_version[64];
char g_note[320]; // what an uncaught exception said
std::atomic<bool> g_installed{false};
std::atomic<int> g_inHandler{0};

constexpr int kFatalSignals[] = {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL};
constexpr int kFatalCount = 5;
struct sigaction g_oldActions[kFatalCount];
alignas(16) char g_altStack[64 * 1024];
std::terminate_handler g_oldTerminate = nullptr;

void writeAll(int fd, const char* text) {
    size_t left = std::strlen(text);
    while (left > 0) {
        const ssize_t written = ::write(fd, text, left);
        if (written <= 0) {
            return;
        }
        text += written;
        left -= static_cast<size_t>(written);
    }
}

void writeNumber(int fd, long long value) {
    char buffer[32];
    int pos = 31;
    buffer[pos] = '\0';
    const bool negative = value < 0;
    unsigned long long v = negative ? 0ULL - static_cast<unsigned long long>(value)
                                    : static_cast<unsigned long long>(value);
    do {
        buffer[--pos] = static_cast<char>('0' + v % 10);
        v /= 10;
    } while (v > 0 && pos > 1);
    if (negative) {
        buffer[--pos] = '-';
    }
    writeAll(fd, buffer + pos);
}

void buildPath(char* out, size_t size, long long stamp) {
    size_t n = std::strlen(g_prefix);
    if (n >= size) {
        n = size - 1;
    }
    std::memcpy(out, g_prefix, n);
    char digits[24];
    int pos = 23;
    digits[pos] = '\0';
    unsigned long long v = stamp < 0 ? 0 : static_cast<unsigned long long>(stamp);
    do {
        digits[--pos] = static_cast<char>('0' + v % 10);
        v /= 10;
    } while (v > 0 && pos > 0);
    const char* tail = ".txt";
    size_t used = n;
    for (const char* p = digits + pos; *p && used + 1 < size; ++p) {
        out[used++] = *p;
    }
    for (const char* p = tail; *p && used + 1 < size; ++p) {
        out[used++] = *p;
    }
    out[used] = '\0';
}

const char* signalText(int sig) {
    switch (sig) {
        case SIGSEGV:
            return "SIGSEGV (invalid memory access)";
        case SIGABRT:
            return "SIGABRT (abort)";
        case SIGBUS:
            return "SIGBUS (bus error)";
        case SIGFPE:
            return "SIGFPE (arithmetic error)";
        case SIGILL:
            return "SIGILL (illegal instruction)";
        default:
            return "signal";
    }
}

void onFatalSignal(int sig) {
    // The first fatal signal writes the report; a second one (the handler itself
    // crashing) only passes through.
    if (g_inHandler.fetch_add(1) == 0) {
        const long long now = static_cast<long long>(::time(nullptr));
        char path[kPathMax + 40];
        buildPath(path, sizeof(path), now);
        const int fd = ::open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) {
            writeAll(fd, "Scrism crash report\nversion: ");
            writeAll(fd, g_version);
            writeAll(fd, "\nsignal: ");
            writeNumber(fd, sig);
            writeAll(fd, " ");
            writeAll(fd, signalText(sig));
            writeAll(fd, "\ntime (unix): ");
            writeNumber(fd, now);
            if (g_note[0] != '\0') {
                writeAll(fd, "\nnote: ");
                writeAll(fd, g_note);
            }
            writeAll(fd, "\n\nbacktrace (innermost call first):\n");
#ifdef __GLIBC__
            void* frames[64];
            const int count = ::backtrace(frames, 64);
            ::backtrace_symbols_fd(frames, count, fd);
#endif
            writeAll(fd, "\nThe full log is in scrism.log next to this file.\n");
            ::close(fd);
        }
        // scrcpy must not keep running without its window.
        ChildRegistry::signalAll(SIGKILL);
    }
    // The handler was reset on entry (SA_RESETHAND): this ends the process the usual way.
    ::raise(sig);
}

void onTerminate() {
    try {
        const std::exception_ptr active = std::current_exception();
        if (active) {
            std::rethrow_exception(active);
        }
        std::snprintf(g_note, sizeof(g_note), "terminate() called without an exception");
    } catch (const std::exception& e) {
        std::snprintf(g_note, sizeof(g_note), "uncaught exception: %s", e.what());
    } catch (...) {
        std::snprintf(g_note, sizeof(g_note), "uncaught exception of an unknown type");
    }
    std::fprintf(stderr, "scrism: %s\n", g_note);
    std::abort(); // SIGABRT: the handler above writes the report
}

} // namespace

void CrashGuard::install(const QString& reportDir, const QString& version) {
    QDir().mkpath(reportDir);
    const QByteArray prefix = QDir::cleanPath(reportDir).toUtf8() + "/crash-";
    std::snprintf(g_prefix, sizeof(g_prefix), "%s", prefix.constData());
    std::snprintf(g_version, sizeof(g_version), "%s", version.toUtf8().constData());
    g_note[0] = '\0';
    if (g_installed.exchange(true)) {
        return; // only the folder and the version changed
    }
    g_inHandler = 0;

#ifdef __GLIBC__
    // The first backtrace() call loads a library; do it now, not inside the handler.
    void* warmup[2];
    ::backtrace(warmup, 2);
#endif

    stack_t stack{};
    stack.ss_sp = g_altStack;
    stack.ss_size = sizeof(g_altStack);
    ::sigaltstack(&stack, nullptr);

    struct sigaction action{};
    action.sa_handler = onFatalSignal;
    ::sigemptyset(&action.sa_mask);
    action.sa_flags = SA_ONSTACK | SA_RESETHAND | SA_NODEFER;
    for (int i = 0; i < kFatalCount; ++i) {
        ::sigaction(kFatalSignals[i], &action, &g_oldActions[i]);
    }
    g_oldTerminate = std::set_terminate(onTerminate);
}

void CrashGuard::uninstall() {
    if (!g_installed.exchange(false)) {
        return;
    }
    for (int i = 0; i < kFatalCount; ++i) {
        ::sigaction(kFatalSignals[i], &g_oldActions[i], nullptr);
    }
    std::set_terminate(g_oldTerminate);
    g_oldTerminate = nullptr;
    g_inHandler = 0;
}

#elif defined(Q_OS_WIN)

namespace {

// Same idea as on Linux: a crash writes a short report next to the log. The programs that
// Scrism started need no help here: they run in a Job Object that Windows closes when the
// process ends, and that ends them too.
constexpr int kPathMax = 600;
wchar_t g_prefix[kPathMax]; // "<report folder>/crash-"
char g_version[64];
char g_note[320];
std::atomic<bool> g_installed{false};
std::atomic<int> g_inHandler{0};
LPTOP_LEVEL_EXCEPTION_FILTER g_oldFilter = nullptr;
std::terminate_handler g_oldTerminate = nullptr;
void (*g_oldAbort)(int) = nullptr;

void writeText(HANDLE file, const char* text) {
    DWORD written = 0;
    ::WriteFile(file, text, static_cast<DWORD>(std::strlen(text)), &written, nullptr);
}

void writeReport(const char* what, unsigned long code, const void* address) {
    if (g_inHandler.fetch_add(1) != 0) {
        return; // the handler itself crashed: do not start again
    }
    const long long now = static_cast<long long>(std::time(nullptr));
    // "<report folder>/crash-<unix time>.txt", put together by hand: nothing here may depend on
    // how the C library formats wide strings.
    wchar_t path[kPathMax + 40];
    size_t used = std::wcslen(g_prefix);
    std::wmemcpy(path, g_prefix, used);
    char digits[32];
    std::snprintf(digits, sizeof(digits), "%lld", now);
    for (const char* d = digits; *d != '\0'; ++d) {
        path[used++] = static_cast<wchar_t>(*d);
    }
    for (const wchar_t* t = L".txt"; *t != L'\0'; ++t) {
        path[used++] = *t;
    }
    path[used] = L'\0';
    HANDLE file = ::CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    char line[256];
    writeText(file, "Scrism crash report\r\nversion: ");
    writeText(file, g_version);
    std::snprintf(line, sizeof(line), "\r\nsignal: %lu %s", code, what);
    writeText(file, line);
    std::snprintf(line, sizeof(line), "\r\naddress: %p", address);
    writeText(file, line);
    std::snprintf(line, sizeof(line), "\r\ntime (unix): %lld", now);
    writeText(file, line);
    if (g_note[0] != '\0') {
        writeText(file, "\r\nnote: ");
        writeText(file, g_note);
    }
    writeText(file, "\r\n\r\nThe full log is in scrism.log next to this file.\r\n");
    ::CloseHandle(file);
}

const char* exceptionText(unsigned long code) {
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:
            return "(invalid memory access)";
        case EXCEPTION_STACK_OVERFLOW:
            return "(stack overflow)";
        case EXCEPTION_ILLEGAL_INSTRUCTION:
            return "(illegal instruction)";
        case EXCEPTION_INT_DIVIDE_BY_ZERO:
            return "(division by zero)";
        case EXCEPTION_IN_PAGE_ERROR:
            return "(page error)";
        default:
            return "(exception)";
    }
}

LONG WINAPI onException(EXCEPTION_POINTERS* info) {
    if (info && info->ExceptionRecord) {
        const unsigned long code = info->ExceptionRecord->ExceptionCode;
        // Debugger breakpoints and C++ exceptions that are caught are not crashes.
        if (code != 0x80000003UL && code != 0xE06D7363UL) {
            writeReport(exceptionText(code), code, info->ExceptionRecord->ExceptionAddress);
        }
    }
    return EXCEPTION_CONTINUE_SEARCH; // Windows ends the process as usual
}

void onAbort(int) {
    writeReport("(abort)", 3, nullptr);
    std::signal(SIGABRT, SIG_DFL);
    std::raise(SIGABRT);
}

void onTerminate() {
    try {
        const std::exception_ptr active = std::current_exception();
        if (active) {
            std::rethrow_exception(active);
        }
        std::snprintf(g_note, sizeof(g_note), "terminate() called without an exception");
    } catch (const std::exception& e) {
        std::snprintf(g_note, sizeof(g_note), "uncaught exception: %s", e.what());
    } catch (...) {
        std::snprintf(g_note, sizeof(g_note), "uncaught exception of an unknown type");
    }
    std::fprintf(stderr, "scrism: %s\n", g_note);
    std::abort(); // raises SIGABRT: onAbort writes the report
}

} // namespace

void CrashGuard::install(const QString& reportDir, const QString& version) {
    QDir().mkpath(reportDir);
    const QString prefix = QDir::cleanPath(reportDir) + QStringLiteral("/crash-");
    std::wmemset(g_prefix, 0, kPathMax);
    prefix.left(kPathMax - 1).toWCharArray(g_prefix);
    std::snprintf(g_version, sizeof(g_version), "%s", version.toUtf8().constData());
    g_note[0] = '\0';
    if (g_installed.exchange(true)) {
        return; // only the folder and the version changed
    }
    g_inHandler = 0;
    g_oldFilter = ::SetUnhandledExceptionFilter(onException);
    g_oldAbort = std::signal(SIGABRT, onAbort);
    g_oldTerminate = std::set_terminate(onTerminate);
}

void CrashGuard::uninstall() {
    if (!g_installed.exchange(false)) {
        return;
    }
    ::SetUnhandledExceptionFilter(g_oldFilter);
    std::signal(SIGABRT, g_oldAbort ? g_oldAbort : SIG_DFL);
    std::set_terminate(g_oldTerminate);
    g_oldFilter = nullptr;
    g_oldAbort = nullptr;
    g_oldTerminate = nullptr;
    g_inHandler = 0;
}

#else

void CrashGuard::install(const QString&, const QString&) {}
void CrashGuard::uninstall() {}

#endif

QString CrashGuard::pendingReport(const QString& reportDir) {
    const QFileInfoList reports = QDir(reportDir).entryInfoList(
        {QStringLiteral("crash-*.txt")}, QDir::Files | QDir::Readable, QDir::Time);
    return reports.isEmpty() ? QString() : reports.first().absoluteFilePath();
}

bool CrashGuard::acknowledge(const QString& reportPath, int keep) {
    const QFileInfo info(reportPath);
    if (!info.exists()) {
        return false;
    }
    const QString seen = reportPath + QStringLiteral(".seen");
    QFile::remove(seen);
    const bool renamed = QFile::rename(reportPath, seen);

    const QFileInfoList old = QDir(info.absolutePath())
                                  .entryInfoList({QStringLiteral("crash-*.txt.seen")},
                                                 QDir::Files, QDir::Time);
    for (qsizetype i = keep; i < old.size(); ++i) {
        QFile::remove(old[i].absoluteFilePath());
    }
    return renamed;
}

QString CrashGuard::signalName(int signal) {
    switch (signal) {
        case SIGSEGV:
            return QObject::tr("SIGSEGV (invalid memory access)");
        case SIGABRT:
            return QObject::tr("SIGABRT (abort)");
        case SIGFPE:
            return QObject::tr("SIGFPE (arithmetic error)");
        case SIGILL:
            return QObject::tr("SIGILL (illegal instruction)");
        case SIGTERM:
            return QObject::tr("SIGTERM (asked to end)");
        case SIGINT:
            return QObject::tr("SIGINT (interrupted)");
#ifdef Q_OS_UNIX
        case SIGBUS:
            return QObject::tr("SIGBUS (bus error)");
        case SIGKILL:
            return QObject::tr("SIGKILL (killed)");
        case SIGHUP:
            return QObject::tr("SIGHUP (terminal closed)");
#endif
        default:
            break;
    }
    return QObject::tr("signal %1").arg(signal);
}

// ---------------------------------------------------------------------------------------

#ifdef Q_OS_UNIX

namespace {

int g_termPipeWrite = -1;
std::atomic<int> g_termCount{0};
std::atomic<bool> g_termExists{false};
constexpr int kTermSignals[] = {SIGINT, SIGTERM, SIGHUP};
constexpr int kTermCount = 3;

void onTerminationSignal(int sig) {
    const int savedErrno = errno;
    if (g_termCount.fetch_add(1) >= 1) {
        // The first request did not finish the job. Do not leave scrcpy behind.
        ChildRegistry::signalAll(SIGKILL);
        ::_exit(128 + sig);
    }
    if (g_termPipeWrite >= 0) {
        const unsigned char byte = static_cast<unsigned char>(sig);
        const ssize_t ignored = ::write(g_termPipeWrite, &byte, 1);
        (void)ignored;
    }
    errno = savedErrno;
}

} // namespace

struct TerminationSignals::Impl {
    int fds[2] = {-1, -1};
    QSocketNotifier* notifier = nullptr;
    struct sigaction old[kTermCount];
    bool active = false;
};

TerminationSignals::TerminationSignals(QObject* parent) : QObject(parent), m_impl(new Impl) {
    if (g_termExists.exchange(true)) {
        logWarn(QStringLiteral("app"), tr("Termination signals are already handled"));
        return;
    }
    if (::pipe2(m_impl->fds, O_CLOEXEC | O_NONBLOCK) != 0) {
        g_termExists = false;
        return;
    }
    g_termCount = 0;
    g_termPipeWrite = m_impl->fds[1];
    m_impl->notifier = new QSocketNotifier(m_impl->fds[0], QSocketNotifier::Read, this);
    connect(m_impl->notifier, &QSocketNotifier::activated, this,
            [this] { onActivated(); });

    struct sigaction action{};
    action.sa_handler = onTerminationSignal;
    ::sigemptyset(&action.sa_mask);
    action.sa_flags = SA_RESTART;
    for (int i = 0; i < kTermCount; ++i) {
        ::sigaction(kTermSignals[i], &action, &m_impl->old[i]);
    }
    m_impl->active = true;
}

TerminationSignals::~TerminationSignals() {
    if (m_impl->active) {
        for (int i = 0; i < kTermCount; ++i) {
            ::sigaction(kTermSignals[i], &m_impl->old[i], nullptr);
        }
        g_termPipeWrite = -1;
        g_termCount = 0;
        g_termExists = false;
        delete m_impl->notifier;
        m_impl->notifier = nullptr;
        ::close(m_impl->fds[0]);
        ::close(m_impl->fds[1]);
    }
    delete m_impl;
}

void TerminationSignals::onActivated() {
    unsigned char bytes[16];
    const ssize_t count = ::read(m_impl->fds[0], bytes, sizeof(bytes));
    for (ssize_t i = 0; i < count; ++i) {
        emit requested(bytes[i]);
    }
}

#else

struct TerminationSignals::Impl {};
TerminationSignals::TerminationSignals(QObject* parent) : QObject(parent), m_impl(new Impl) {}
TerminationSignals::~TerminationSignals() {
    delete m_impl;
}
void TerminationSignals::onActivated() {}

#endif

} // namespace scrism
