#include "ProcessGroup.h"

#include <QElapsedTimer>
#include <QThread>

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

#include <map>
#include <mutex>
#endif

namespace scrism {
namespace ProcessGroup {

#ifdef Q_OS_WIN

namespace {

std::mutex g_mutex;
std::map<qint64, HANDLE> g_jobs; // program pid -> job

HANDLE jobFor(qint64 id) {
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto it = g_jobs.find(id);
    return it == g_jobs.end() ? nullptr : it->second;
}

} // namespace

bool attach(qint64 pid) {
    if (pid <= 0) {
        return false;
    }
    HANDLE job = ::CreateJobObjectW(nullptr, nullptr);
    if (!job) {
        return false;
    }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!::SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits,
                                   sizeof(limits))) {
        ::CloseHandle(job);
        return false;
    }
    HANDLE process =
        ::OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, static_cast<DWORD>(pid));
    if (!process) {
        ::CloseHandle(job);
        return false;
    }
    const BOOL assigned = ::AssignProcessToJobObject(job, process);
    ::CloseHandle(process);
    if (!assigned) {
        ::CloseHandle(job);
        return false;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto old = g_jobs.find(pid);
    if (old != g_jobs.end()) {
        ::CloseHandle(old->second);
        g_jobs.erase(old);
    }
    g_jobs[pid] = job;
    return true;
}

void release(qint64 id) {
    HANDLE job = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        const auto it = g_jobs.find(id);
        if (it == g_jobs.end()) {
            return;
        }
        job = it->second;
        g_jobs.erase(it);
    }
    ::CloseHandle(job); // KILL_ON_JOB_CLOSE ends whatever is left in it
}

QList<qint64> members(qint64 id, qint64, const QString&) {
    QList<qint64> pids;
    HANDLE job = jobFor(id);
    if (!job) {
        return pids;
    }
    constexpr int kMax = 256;
    alignas(8) char buffer[sizeof(JOBOBJECT_BASIC_PROCESS_ID_LIST) + kMax * sizeof(ULONG_PTR)];
    auto* list = reinterpret_cast<JOBOBJECT_BASIC_PROCESS_ID_LIST*>(buffer);
    if (!::QueryInformationJobObject(job, JobObjectBasicProcessIdList, list, sizeof(buffer),
                                     nullptr)) {
        return pids;
    }
    for (DWORD i = 0; i < list->NumberOfProcessIdsInList; ++i) {
        pids.append(static_cast<qint64>(list->ProcessIdList[i]));
    }
    return pids;
}

int signalMembers(qint64 id, int signal, qint64) {
    HANDLE job = jobFor(id);
    if (!job) {
        return 0;
    }
    const int found = static_cast<int>(members(id).size());
    if (found == 0) {
        return 0;
    }
    if (signal == kKill) {
        ::TerminateJobObject(job, 1);
    }
    return found;
}

bool endBlocking(qint64 id, int graceMs, qint64) {
    if (signalMembers(id, kTerm) == 0) {
        return true;
    }
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < graceMs) {
        if (members(id).isEmpty()) {
            return true;
        }
        QThread::msleep(20);
    }
    signalMembers(id, kKill);
    clock.restart();
    while (clock.elapsed() < 1000) {
        if (members(id).isEmpty()) {
            return true;
        }
        QThread::msleep(20);
    }
    return members(id).isEmpty();
}

#else // not Windows: this folder is the Windows version, nothing is tracked elsewhere

bool attach(qint64) { return false; }
void release(qint64) {}
QList<qint64> members(qint64, qint64, const QString&) { return {}; }
int signalMembers(qint64, int, qint64) { return 0; }
bool endBlocking(qint64, int, qint64) { return true; }

#endif

} // namespace ProcessGroup
} // namespace scrism
