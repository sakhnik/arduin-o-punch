#include "terminal.hpp"

#include <cerrno>
#include <csignal>

namespace HAL::Terminal {

namespace {

constexpr int kMaxHooks = 8;
Hook g_suspend[kMaxHooks];
Hook g_resume[kMaxHooks];
volatile std::sig_atomic_t g_count = 0;
bool g_installed = false;

void RunSuspend()
{
    for (int i = g_count - 1; i >= 0; --i)
        g_suspend[i]();
}

void RunResume()
{
    for (int i = 0; i < g_count; ++i)
        g_resume[i]();
}

// Restore the default action for `sig`, unblock it and deliver it to ourselves.
void ResetAndRaise(int sig)
{
    struct sigaction sa{};
    sa.sa_handler = SIG_DFL;
    sigemptyset(&sa.sa_mask);
    sigaction(sig, &sa, nullptr);

    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, sig);
    sigprocmask(SIG_UNBLOCK, &set, nullptr);   // blocked while inside its own handler

    raise(sig);
}

void OnCont(int)
{
    int saved = errno;
    RunResume();
    errno = saved;
}

void OnTstp(int)
{
    int saved = errno;

    RunSuspend();
    ResetAndRaise(SIGTSTP);   // process stops here; OnCont runs when it is resumed

    // Resumed: re-arm our handler.
    struct sigaction sa{};
    sa.sa_handler = OnTstp;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigaction(SIGTSTP, &sa, nullptr);

    errno = saved;
}

void OnFatal(int sig)
{
    RunSuspend();
    ResetAndRaise(sig);       // terminate with the correct exit status
}

// Install `handler` only if the application has not set its own disposition.
void InstallIfDefault(int sig, void (*handler)(int))
{
    struct sigaction old{};
    if (sigaction(sig, nullptr, &old) != 0 || old.sa_handler != SIG_DFL)
        return;

    struct sigaction sa{};
    sa.sa_handler = handler;
    sigemptyset(&sa.sa_mask);
    sigaction(sig, &sa, nullptr);
}

} // namespace

void AddHooks(Hook onSuspend, Hook onResume)
{
    if (g_count >= kMaxHooks)
        return;

    g_suspend[g_count] = onSuspend;
    g_resume[g_count] = onResume;
    g_count = g_count + 1;

    if (g_installed)
        return;
    g_installed = true;

    struct sigaction sa{};
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;

    sa.sa_handler = OnTstp;
    sigaction(SIGTSTP, &sa, nullptr);

    sa.sa_handler = OnCont;
    sigaction(SIGCONT, &sa, nullptr);

    InstallIfDefault(SIGINT, OnFatal);
    InstallIfDefault(SIGTERM, OnFatal);
    InstallIfDefault(SIGHUP, OnFatal);
}

} // namespace HAL::Terminal
