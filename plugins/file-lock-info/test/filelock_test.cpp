#include <windows.h>
#include <objbase.h>
#include <restartmanager.h>

#include <string>
#include <vector>

#include "common_tests.h"
#include "filelock.h"
#include "fileprobe.h"
#include "stderrharness.h"
#include "wincmd.h"
#include "winexit.h"
#include "winpath.h"
#include "winproc.h"
#include "wintext.h"

#include "testharness.h"

using TestHarness::check;

namespace {

std::wstring tempRoot()
{
    return FileProbe::tempRoot(L"SeerFileLockTests");
}

bool makeDirectory(const std::wstring &path)
{
    return FileProbe::makeDirectoryTree(path);
}

std::vector<std::wstring> makeArgv(std::initializer_list<const wchar_t *> parts)
{
    std::vector<std::wstring> result;
    for (const auto *part : parts) {
        result.emplace_back(part);
    }
    return result;
}

filelock::LockReport reportWith(const size_t users,
                                const bool truncated = false)
{
    filelock::LockReport report;
    report.ok        = true;
    report.exitCode  = WinExit::kOk;
    report.filePath  = L"C:\\temp\\locked.txt";
    report.truncated = truncated;
    for (size_t index = 0; index < users; ++index) {
        filelock::LockUser user;
        user.applicationType = index == 0 ? L"Application" : L"Service";
        user.name            = L"app" + std::to_wstring(index);
        user.pid             = static_cast<DWORD>(1000 + index);
        user.startTimeKnown  = true;
        user.startTime       = 132000000000000000ULL + index;
        if (index == 1) {
            user.identityChanged = true;
        }
        else {
            user.executableAccessible = true;
            user.executablePath       = L"C:\\apps\\app"
                                        + std::to_wstring(index) + L".exe";
        }
        report.users.push_back(user);
    }
    return report;
}

void testArgumentParsing(const std::wstring &file)
{
    std::wstring error;
    const auto plain = filelock::parseArguments(
        makeArgv({L"file_lock_info.exe", L"--input", file.c_str()}), &error);
    check(plain.has_value(), "a plain request parses: "
                                 + WinText::toUtf8(error));
    check(plain && !plain->admin, "admin defaults to false");

    const auto elevated = filelock::parseArguments(
        makeArgv({L"x.exe", L"--input", file.c_str(), L"--admin"}));
    check(elevated && elevated->admin, "the admin flag is read");

    check(!filelock::parseArguments(makeArgv({L"x.exe"})).has_value(),
          "a missing input is rejected");
    check(!filelock::parseArguments(makeArgv({L"x.exe", L"--input", L""}))
               .has_value(),
          "an empty input is rejected");
    check(!filelock::parseArguments(
              makeArgv({L"x.exe", L"--input", file.c_str(), L"--input",
                        file.c_str()}))
               .has_value(),
          "a duplicated input is rejected");
    check(!filelock::parseArguments(
              makeArgv({L"x.exe", L"--input", file.c_str(), L"--bogus"}))
               .has_value(),
          "an unknown option is rejected");
    check(!filelock::parseArguments(
              makeArgv({L"x.exe", L"--input", file.c_str(), L"extra"}))
               .has_value(),
          "a stray positional argument is rejected");
}

void testReportFormatting()
{
    const auto empty = filelock::formatReportText(reportWith(0));
    check(empty.find(L"No application reported.") != std::wstring::npos,
          "an empty result uses the exact documented wording");
    check(empty.find(L"driver, a protected process") != std::wstring::npos,
          "the empty result names the cases it cannot see");
    check(empty.find(L"administrator") == std::wstring::npos,
          "an empty result does not offer an irrelevant administrator hint");

    const auto two = filelock::formatReportText(reportWith(2));
    check(two.find(L"2 application(s) using this file") != std::wstring::npos,
          "the number of applications is reported");
    check(two.find(L"app0") != std::wstring::npos
              && two.find(L"PID:  1000") != std::wstring::npos,
          "each user reports its name and identifier");
    check(two.find(L"C:\\apps\\app0.exe") != std::wstring::npos,
          "an accessible executable path is shown");
    check(two.find(L"process identifier changed") != std::wstring::npos,
          "a reused identifier withholds the details instead of misreporting");
    check(two.find(L"Started: ") != std::wstring::npos,
          "a known start time is shown");

    const auto truncated = filelock::formatReportText(reportWith(3, true));
    check(truncated.find(L"Only the first") != std::wstring::npos,
          "a truncated list says so");
    check(truncated.find(L"... and ") == std::wstring::npos,
          "exactly 3 users does not show an omitted note");

    const auto five = filelock::formatReportText(reportWith(5));
    check(five.find(L"5 application(s) using this file") != std::wstring::npos,
          "the total application count is reported");
    check(five.find(L"app2") != std::wstring::npos,
          "the third user is rendered");
    check(five.find(L"app3") == std::wstring::npos
              && five.find(L"app4") == std::wstring::npos,
          "users beyond the limit are not rendered in full");
    check(five.find(L"... and 2 more application(s) using this file (3 of 5 shown).")
              != std::wstring::npos,
          "an omitted count note is present when users exceed the display limit");

    auto elevated = reportWith(0);
    elevated.elevated = true;
    check(filelock::formatReportText(elevated).find(L"administrator")
              == std::wstring::npos,
          "an elevated report does not offer an administrator hint");

    auto unreadable = reportWith(1);
    unreadable.users[0].executableAccessible = false;
    unreadable.users[0].executablePath.clear();
    const auto hidden = filelock::formatReportText(unreadable);
    check(hidden.find(L"Executable: not accessible") != std::wstring::npos,
          "an unreadable path is stated plainly");
    check(hidden.find(L"Some details need administrator rights.")
              != std::wstring::npos,
          "only an unreadable path offers the administrator hint");

    auto elevatedUnreadable = unreadable;
    elevatedUnreadable.elevated = true;
    check(filelock::formatReportText(elevatedUnreadable)
                  .find(L"even with administrator rights")
              != std::wstring::npos,
          "an elevated report does not suggest elevating again");

    auto failed = reportWith(0);
    failed.ok       = false;
    failed.exitCode = WinExit::kUnsupported;
    failed.message  = L"the Restart Manager is not available on this system";
    const auto text = filelock::formatReportText(failed);
    check(text.find(L"not available") != std::wstring::npos,
          "a failed query shows its message");
    check(text.find(L"No application reported") == std::wstring::npos,
          "a failed query is not presented as an empty result");
}

// The real backend, against a file that either is or is not held open.
void testRestartManagerBackend(const std::wstring &root,
                               const std::wstring &probeChild)
{
    const std::wstring directory = root + L"\\backend \u6d4b\u8bd5";
    makeDirectory(directory);
    const std::wstring file = directory + L"\\locked file.txt";
    FileProbe::writeTextFile(file, "contents");

    const auto idle = filelock::queryRestartManager(file);
    check(idle.ok, "the Restart Manager query succeeds: "
                       + WinText::toUtf8(idle.message));
    check(idle.users.empty(),
          "a file nobody holds is reported as having no users");
    check(filelock::formatReportText(idle).find(L"No application reported")
              != std::wstring::npos,
          "the idle case uses the documented wording");

    const auto missing = filelock::queryRestartManager(directory + L"\\absent.txt");
    check(!missing.ok && missing.exitCode == WinExit::kNotFound,
          "a missing file is rejected before the session starts");

    if (probeChild.empty()) {
        return;
    }
    // A controlled process holding the file exclusively is what the backend must
    // find; the report is only meaningful if it does.
    FileProbe::writeTextFile(directory + L"\\holder-report.txt", "");
    WinProc::LaunchOptions options;
    options.workingDirectory = directory;
    options.noWindow         = true;
    WinProc::Child holder;
    std::wstring error;
    if (!WinProc::createChild(
            probeChild,
            {directory + L"\\holder-report.txt", L"hold-file", file, L"6000"},
            options, nullptr, &holder, &error)) {
        check(false, "the holding child started: " + WinText::toUtf8(error));
        return;
    }
    std::string holderReport;
    for (int attempt = 0; attempt < 100; ++attempt) {
        holderReport = FileProbe::readTextFile(
            directory + L"\\holder-report.txt");
        if (FileProbe::reportField(holderReport, "held") == L"1") {
            break;
        }
        Sleep(50);
    }
    check(FileProbe::reportField(holderReport, "held") == L"1",
          "the controlled process holds the file exclusively");

    const auto held = filelock::queryRestartManager(file);
    check(held.ok, "the Restart Manager query succeeds while the file is held: "
                       + WinText::toUtf8(held.message));
    std::cout << "  [info] users while held: " << held.users.size() << '\n';
    bool foundHolder = false;
    for (const auto &user : held.users) {
        if (user.pid == holder.pid) {
            foundHolder = true;
        }
    }
    check(foundHolder,
          "the process holding the file is reported by the Restart Manager");
    if (foundHolder) {
        const auto text = filelock::formatReportText(held);
        check(text.find(std::to_wstring(holder.pid)) != std::wstring::npos,
              "the holder's identifier appears in the report");
    }

    WinProc::terminateChild(&holder);
}

// The failed-query contract: a query that failed is not a report, so it opens no
// result dialog and its reason goes to the helper's error dialog instead. The test completing at all is part of the proof: a
// wrongly opened dialog would block this process until ctest kills it. The
// success path ends in the modal system dialog itself and is covered by the
// manual acceptance list in the README, because an in-process call would block
// on it by design.
void testFailedQueryIsNeverPresented(const std::wstring &file)
{
    auto failing     = reportWith(0);
    failing.ok       = false;
    failing.exitCode = WinExit::kUnsupported;
    failing.message  = L"the Restart Manager is not available on this system";
    const filelock::LockQuery broken = [&](const std::wstring &) {
        return failing;
    };

    StderrHarness::Capture capture;
    const int code = filelock::run({L"file_lock_info.exe", L"--input", file},
                                   broken);
    const auto written = capture.drain();
    check(code == WinExit::kUnsupported,
          "a failed query reports the query's own exit code");
    check(written.find("the Restart Manager is not available")
              != std::string::npos,
          "a failed query explains itself on the helper's error channel");

    // A backend refusal that carries no specific exit code still fails the
    // action instead of presenting an error text as a result.
    auto generic     = reportWith(0);
    generic.ok       = false;
    generic.exitCode = WinExit::kOk;
    generic.message  = L"the query could not be completed";
    const filelock::LockQuery genericBroken = [&](const std::wstring &) {
        return generic;
    };
    StderrHarness::Capture genericCapture;
    check(filelock::run({L"file_lock_info.exe", L"--input", file},
                        genericBroken)
          == WinExit::kFailure,
          "a failed query without its own exit code fails generically");
    genericCapture.drain();
}

void testUsageWithInjectedQuery(const std::wstring &file)
{
    // The launcher must reject an unusable request through its own validation
    // instead of showing anything.
    const auto request = filelock::parseArguments(
        {L"file_lock_info.exe", L"--input", file, L"--bogus"});
    check(!request.has_value(), "an unusable request never reaches the query");
}

void testKillResultWording()
{
    filelock::KillResult killed;
    killed.ok              = true;
    killed.closedCount     = 2;
    killed.outcomeVerified = true;
    const auto text        = filelock::formatKillResultText(killed);
    check(text.find(L"2 application(s) were closed.") != std::wstring::npos,
          "a successful kill reports the number of closed holders");
    check(text.find(L"still remain") == std::wstring::npos,
          "a clean kill does not report remaining holders");
    check(text.find(L"Critical system processes") != std::wstring::npos,
          "a successful kill states what the Restart Manager cannot stop");
    check(text.find(L"Services may be restarted") != std::wstring::npos,
          "a successful kill does not promise services stay stopped");

    filelock::KillResult partial = killed;
    partial.closedCount          = 1;
    partial.remainingCount       = 2;
    const auto partialText       = filelock::formatKillResultText(partial);
    check(partialText.find(L"1 application(s) were closed.")
              != std::wstring::npos,
          "a kill with remaining holders still reports the closed count");
    check(partialText.find(L"2 holder(s) still remain on this file.")
              != std::wstring::npos,
          "a kill with remaining holders reports how many remain");

    filelock::KillResult unverified;
    unverified.ok          = true;
    unverified.closedCount = 0;
    const auto unverifiedText = filelock::formatKillResultText(unverified);
    check(unverifiedText.find(L"could not be checked afterwards")
              != std::wstring::npos,
          "an unverified outcome says the remaining holders are unknown");
    check(unverifiedText.find(L"were closed") == std::wstring::npos,
          "an unverified outcome never claims a closed count");

    filelock::KillResult failed;
    failed.message = L"shut down refused";
    check(filelock::formatKillResultText(failed) == L"shut down refused",
          "a failed kill shows its own reason and nothing else");

    const auto rebootPermission = filelock::formatKillFailureMessage(
        ERROR_FAIL_NOACTION_REBOOT, false, {}, RmRebootReasonPermissionDenied);
    check(rebootPermission.find(L"error 350") != std::wstring::npos
              && rebootPermission.find(L"--admin") != std::wstring::npos,
          "a permission-blocked non-admin 350 explains why and offers --admin");

    const auto rebootCritical = filelock::formatKillFailureMessage(
        ERROR_FAIL_NOACTION_REBOOT, false, {}, RmRebootReasonCriticalProcess);
    check(rebootCritical.find(L"error 350") != std::wstring::npos
              && rebootCritical.find(L"system restart") != std::wstring::npos
              && rebootCritical.find(L"--admin") == std::wstring::npos,
          "a critical-process 350 does not offer a futile --admin retry");

    const auto rebootMixed = filelock::formatKillFailureMessage(
        ERROR_FAIL_NOACTION_REBOOT, false, {},
        RmRebootReasonPermissionDenied | RmRebootReasonCriticalProcess);
    check(rebootMixed.find(L"system restart") != std::wstring::npos
              && rebootMixed.find(L"--admin") == std::wstring::npos,
          "a mixed permission and critical 350 does not offer --admin");

    const auto rebootAdmin = filelock::formatKillFailureMessage(
        ERROR_FAIL_NOACTION_REBOOT, true, {}, RmRebootReasonCriticalProcess);
    check(rebootAdmin.find(L"even with administrator rights")
              != std::wstring::npos
              && rebootAdmin.find(L"--admin") == std::wstring::npos,
          "a reboot-blocked elevated shutdown does not suggest elevating again");

    filelock::KillResult partialCleared;
    partialCleared.outcomeVerified = true;
    partialCleared.closedCount     = 2;
    partialCleared.remainingCount  = 0;
    const auto failCleared = filelock::formatKillFailureMessage(
        ERROR_FAIL_SHUTDOWN, false, partialCleared);
    check(failCleared.find(L"2 application(s) were closed, and no holders remain")
              != std::wstring::npos
              && failCleared.find(L"remaining holder(s) could not be shut down")
                     == std::wstring::npos
              && failCleared.find(L"--admin") == std::wstring::npos,
          "a 351 failure with zero remaining holders avoids contradiction");

    filelock::KillResult emptyCleared;
    emptyCleared.outcomeVerified = true;
    emptyCleared.closedCount     = 0;
    emptyCleared.remainingCount  = 0;
    const auto failEmptyCleared = filelock::formatKillFailureMessage(
        ERROR_FAIL_SHUTDOWN, false, emptyCleared);
    check(failEmptyCleared.find(L"no holders remain") != std::wstring::npos
              && failEmptyCleared.find(L"--admin") == std::wstring::npos,
          "a 351 failure with zero closed and zero remaining holders stays coherent");

    filelock::KillResult partialFailure;
    partialFailure.outcomeVerified = true;
    partialFailure.closedCount     = 2;
    partialFailure.remainingCount  = 1;
    const auto failNonAdmin = filelock::formatKillFailureMessage(
        ERROR_FAIL_SHUTDOWN, false, partialFailure);
    check(failNonAdmin.find(L"2 application(s) were closed, but 1 remaining")
              != std::wstring::npos
              && failNonAdmin.find(L"--admin") != std::wstring::npos,
          "a partial shutdown failure reports closed and remaining counts");

    const auto failAdmin = filelock::formatKillFailureMessage(
        ERROR_FAIL_SHUTDOWN, true, partialFailure);
    check(failAdmin.find(L"2 application(s) were closed, but 1 remaining")
              != std::wstring::npos
              && failAdmin.find(L"--admin") == std::wstring::npos,
          "an elevated partial shutdown failure does not suggest elevating again");

    const auto accessAdmin = filelock::formatKillFailureMessage(
        ERROR_ACCESS_DENIED, true, {});
    check(accessAdmin.find(L"even with administrator rights")
              != std::wstring::npos
              && accessAdmin.find(L"--admin") == std::wstring::npos,
          "an elevated access failure does not suggest elevating again");
}

void testReportActions(const std::wstring &file)
{
    const auto report = reportWith(2);
    const filelock::LockQuery query = [&](const std::wstring &) {
        return report;
    };

    int killerCalls = 0;
    const filelock::LockKiller killer = [&](const std::wstring &) {
        ++killerCalls;
        filelock::KillResult result;
        result.ok              = true;
        result.closedCount     = 2;
        result.outcomeVerified = true;
        return result;
    };

    const filelock::ReportPresenter closePresenter
        = [](const filelock::LockReport &, const std::wstring &text) {
              check(text.find(L"app0") != std::wstring::npos,
                    "the report text reaches the presenter");
              return filelock::ReportAction::Close;
          };
    StderrHarness::Capture closeCapture;
    check(filelock::run({L"x.exe", L"--input", file}, query, closePresenter,
                        killer)
              == WinExit::kOk,
          "OK closes the report and exits successfully");
    check(killerCalls == 0, "OK never invokes the kill backend");
    closeCapture.drain();

    const filelock::ReportPresenter killPresenter
        = [](const filelock::LockReport &, const std::wstring &) {
              return filelock::ReportAction::Kill;
          };
    const filelock::LockQuery emptyQuery = [](const std::wstring &) {
        return reportWith(0);
    };
    StderrHarness::Capture emptyCapture;
    check(filelock::run({L"x.exe", L"--input", file}, emptyQuery, killPresenter,
                        killer)
              == WinExit::kOk,
          "an empty report exits cleanly even if kill is returned");
    check(killerCalls == 0, "an empty report never invokes the kill backend");
    emptyCapture.drain();

    StderrHarness::Capture killCapture;
    check(filelock::run({L"x.exe", L"--input", file}, query, killPresenter,
                        killer)
              == WinExit::kOk,
          "Kill runs the shutdown and exits successfully");
    check(killerCalls == 1, "Kill invokes the kill backend exactly once");
    check(killCapture.drain().empty(),
          "a successful kill writes nothing to the error channel");

    const filelock::LockKiller failingKiller = [](const std::wstring &) {
        filelock::KillResult result;
        result.exitCode = WinExit::kFailure;
        result.message  = L"the applications could not be shut down (error 5).";
        return result;
    };
    StderrHarness::Capture failCapture;
    check(filelock::run({L"x.exe", L"--input", file}, query, killPresenter,
                        failingKiller)
              == WinExit::kFailure,
          "a failed kill returns the shutdown's own exit code");
    check(failCapture.drain().find("could not be shut down")
              != std::string::npos,
          "a failed kill explains itself on the helper's error channel");

    const filelock::LockKiller genericFailingKiller = [](const std::wstring &) {
        filelock::KillResult result;
        result.exitCode = WinExit::kOk;
        result.message  = L"shutdown failed without specific code";
        return result;
    };
    StderrHarness::Capture genericFailCapture;
    check(filelock::run({L"x.exe", L"--input", file}, query, killPresenter,
                        genericFailingKiller)
              == WinExit::kFailure,
          "a failed kill without its own exit code fails generically");
    genericFailCapture.drain();

    const filelock::ReportPresenter failedPresenter
        = [](const filelock::LockReport &, const std::wstring &) {
              return filelock::ReportAction::Failed;
          };
    StderrHarness::Capture dialogCapture;
    check(filelock::run({L"x.exe", L"--input", file}, query, failedPresenter,
                        killer)
              == WinExit::kFailure,
          "an unavailable report dialog fails instead of reporting success");
    dialogCapture.drain();
}

// The real shutdown backend against a held file: the controlled process must
// be gone afterwards, and a fresh query must no longer report a holder.
void testForceShutdownBackend(const std::wstring &root,
                              const std::wstring &probeChild)
{
    const std::wstring directory = root + L"\\shutdown test";
    makeDirectory(directory);
    const auto missing = filelock::forceShutdownHolders(
        directory + L"\\missing target.txt");
    check(!missing.ok && missing.exitCode == WinExit::kNotFound,
          "shutdown rejects a missing file before opening a session");

    const std::wstring idleFile = directory + L"\\idle target.txt";
    FileProbe::writeTextFile(idleFile, "idle");
    const auto idleKill = filelock::forceShutdownHolders(idleFile);
    check(idleKill.ok && idleKill.outcomeVerified && idleKill.closedCount == 0
              && idleKill.remainingCount == 0,
          "shutdown on an unheld file succeeds with zero closed");

    if (probeChild.empty()) {
        return;
    }
    const std::wstring file = directory + L"\\kill target.txt";
    FileProbe::writeTextFile(file, "contents");
    FileProbe::writeTextFile(directory + L"\\holder-report.txt", "");

    WinProc::LaunchOptions options;
    options.workingDirectory = directory;
    options.noWindow         = true;
    WinProc::Child holder;
    std::wstring error;
    // The child outlives the shutdown window by far: if it were merely timing
    // out, the assertion below could not tell a real shutdown from an exit.
    if (!WinProc::createChild(
            probeChild,
            {directory + L"\\holder-report.txt", L"hold-file", file, L"60000"},
            options, nullptr, &holder, &error)) {
        check(false, "the holding child started: " + WinText::toUtf8(error));
        return;
    }
    std::string holderReport;
    for (int attempt = 0; attempt < 100; ++attempt) {
        holderReport
            = FileProbe::readTextFile(directory + L"\\holder-report.txt");
        if (FileProbe::reportField(holderReport, "held") == L"1") {
            break;
        }
        Sleep(50);
    }
    check(FileProbe::reportField(holderReport, "held") == L"1",
          "the controlled process holds the file before shutdown");

    const auto killed = filelock::forceShutdownHolders(file);
    check(killed.ok, "the shutdown backend succeeds: "
                         + WinText::toUtf8(killed.message));
    check(killed.closedCount >= 1 && killed.remainingCount == 0,
          "the shutdown backend counts the holder it closed");
    check(WaitForSingleObject(holder.process, 1000) == WAIT_OBJECT_0,
          "the holding process is no longer running");
    const auto after = filelock::queryRestartManager(file);
    check(after.ok && after.users.empty(),
          "a fresh query finds no holder after the shutdown");
    WinProc::terminateChild(&holder);
}

}  // namespace

int main(int argc, char *argv[])
{
    const HRESULT comResult = CoInitializeEx(
        nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    std::wstring probeChild;
    if (argc > 2) {
        probeChild = WinText::fromUtf8(argv[2]);
    }

    const std::wstring root = tempRoot();
    makeDirectory(root);
    const std::wstring file = root + L"\\target file.txt";
    FileProbe::writeTextFile(file, "target");

    TestHarness::section("file-lock-info: argument parsing");
    testArgumentParsing(file);
    TestHarness::section("file-lock-info: report text");
    testReportFormatting();
    TestHarness::section("file-lock-info: restart manager backend");
    testRestartManagerBackend(root, probeChild);
    TestHarness::section("file-lock-info: failed query handling");
    testFailedQueryIsNeverPresented(file);
    TestHarness::section("file-lock-info: kill result wording");
    testKillResultWording();
    TestHarness::section("file-lock-info: report actions");
    testReportActions(file);
    TestHarness::section("file-lock-info: shutdown backend");
    testForceShutdownBackend(root, probeChild);
    TestHarness::section("file-lock-info: usage");
    testUsageWithInjectedQuery(file);

    CommonTests::run(probeChild);

    if (SUCCEEDED(comResult)) {
        CoUninitialize();
    }
    return TestHarness::summarize("filelock_test");
}
