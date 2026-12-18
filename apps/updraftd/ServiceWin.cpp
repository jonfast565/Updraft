// Untested: written without access to a Windows machine. See README "Not verified".
#include "ServiceWin.h"

#include <QCoreApplication>
#include <QtCore/qt_windows.h>
#include <chrono>
#include <future>
#include <thread>

namespace {
SERVICE_STATUS_HANDLE g_handle = nullptr;
SERVICE_STATUS g_status{};
std::promise<bool> g_started;
bool g_startedSet = false;

void report(DWORD state, DWORD waitHintMs = 0, DWORD exitCode = NO_ERROR)
{
    g_status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    g_status.dwCurrentState = state;
    g_status.dwControlsAccepted = state == SERVICE_START_PENDING ? 0 : (SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN);
    g_status.dwWaitHint = waitHintMs;
    g_status.dwWin32ExitCode = exitCode;
    if (g_handle) SetServiceStatus(g_handle, &g_status);
}

DWORD WINAPI controlHandler(DWORD control, DWORD, LPVOID, LPVOID)
{
    switch (control) {
    case SERVICE_CONTROL_STOP:
    case SERVICE_CONTROL_SHUTDOWN:
        report(SERVICE_STOP_PENDING, 15000);
        QMetaObject::invokeMethod(QCoreApplication::instance(), &QCoreApplication::quit, Qt::QueuedConnection);
        return NO_ERROR;
    case SERVICE_CONTROL_INTERROGATE:
        return NO_ERROR;
    default:
        return ERROR_CALL_NOT_IMPLEMENTED;
    }
}

void WINAPI serviceMain(DWORD, LPWSTR *)
{
    g_handle = RegisterServiceCtrlHandlerExW(L"", controlHandler, nullptr);   // name is ignored for own-process services
    if (!g_handle) return;
    report(SERVICE_START_PENDING, 5000);
    report(SERVICE_RUNNING);
    if (!g_startedSet) { g_startedSet = true; g_started.set_value(true); }
}
} // namespace

bool beginWindowsService(QString *err)
{
    auto result = g_started.get_future();
    std::thread([] {
        wchar_t empty[] = L"";
        const SERVICE_TABLE_ENTRYW table[] = {{empty, serviceMain}, {nullptr, nullptr}};
        if (!StartServiceCtrlDispatcherW(table) && !g_startedSet) { g_startedSet = true; g_started.set_value(false); }
    }).detach();
    if (result.wait_for(std::chrono::seconds(10)) != std::future_status::ready || !result.get()) {
        if (err) *err = QStringLiteral("not started by the Service Control Manager (run without --service for a console session)");
        return false;
    }
    return true;
}

void endWindowsService(int exitCode)
{
    report(SERVICE_STOPPED, 0, exitCode == 0 ? NO_ERROR : ERROR_SERVICE_SPECIFIC_ERROR);
}
