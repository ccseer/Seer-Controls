#pragma once

#include <windows.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace filelock {

// Bounded growth for the Restart Manager list: a hostile or very busy machine
// cannot make the helper allocate without limit.
inline constexpr UINT kInitialEntries = 16;
inline constexpr UINT kMaximumEntries = 4096;
inline constexpr int kMaximumAttempts = 6;

// Presentation bound: each holding process renders 5-6 lines of details.
// Bounding the displayed entries keeps the modal report dialog within standard
// screen bounds and ensures both of its buttons remain reachable.
inline constexpr size_t kMaxDisplayUsers = 3;

struct LockUser {
    std::wstring applicationType;
    std::wstring name;
    DWORD pid = 0;
    bool startTimeKnown = false;
    unsigned long long startTime = 0;
    std::wstring executablePath;
    bool executableAccessible = false;
    bool identityChanged = false;
};

struct LockReport {
    bool ok = false;
    int exitCode = 1;
    std::wstring message;
    std::wstring filePath;
    std::vector<LockUser> users;
    bool truncated = false;
    unsigned long long queriedAt = 0;
    bool elevated = false;
    DWORD rebootReasons = 0;
};

// Injected so the query can be tested without the Restart Manager.
using LockQuery = std::function<LockReport(const std::wstring &filePath)>;

struct KillResult {
    bool ok = false;
    int exitCode = 1;
    std::wstring message;
    size_t closedCount = 0;
    size_t remainingCount = 0;
    // False when the post-shutdown query could not confirm which holders are
    // left. The count is then unknown, not zero and not the pre-shutdown
    // total, so the outcome must not present it as a result.
    bool outcomeVerified = false;
};

// Injected so the destructive step can be tested without closing real
// applications. The system implementation is forceShutdownHolders().
using LockKiller = std::function<KillResult(const std::wstring &filePath)>;

enum class ReportAction { Close, Kill, Failed };

// Injected so the two-button report can be tested without a modal dialog. The
// system implementation returns the button the user pressed.
using ReportPresenter
    = std::function<ReportAction(const LockReport &report,
                                 const std::wstring &reportText)>;

struct Request {
    std::wstring filePath;
    bool admin = false;
};

std::optional<Request> parseArguments(const std::vector<std::wstring> &arguments,
                                      std::wstring *error = nullptr);

bool processIsElevated();

// Restart Manager backend: start a session, register the exact file, retrieve
// the affected applications and services, and end the session on every path.
LockReport queryRestartManager(const std::wstring &filePath);

LockQuery systemLockQuery();

std::wstring formatReportText(const LockReport &report);

// Restart Manager backend: register the exact file in a fresh session and
// force every reported holder to shut down. When RmShutdown reports a partial
// or reboot-required failure (for example ERROR_FAIL_SHUTDOWN or
// ERROR_FAIL_NOACTION_REBOOT), the result carries the failure code, any verified
// partial counts, and an elevation hint only when not already elevated.
KillResult forceShutdownHolders(const std::wstring &filePath);
LockKiller systemLockKiller();

std::wstring formatKillResultText(const KillResult &result);
std::wstring formatKillFailureMessage(DWORD status, bool elevated,
                                      const KillResult &result,
                                      DWORD rebootReasons = 0);

ReportPresenter systemReportPresenter();

// Runs the query and shows the report in a system-owned modal dialog with two
// buttons: OK only closes and changes nothing; Kill All Processes force-shuts
// the holders, then shows the outcome in a second system dialog. A query that
// failed is not a report: it opens the helper's error dialog instead.
int run(const std::vector<std::wstring> &arguments, const LockQuery &query,
        const ReportPresenter &presenter, const LockKiller &killer);
int run(const std::vector<std::wstring> &arguments, const LockQuery &query);
int run(const std::vector<std::wstring> &arguments);

}  // namespace filelock
