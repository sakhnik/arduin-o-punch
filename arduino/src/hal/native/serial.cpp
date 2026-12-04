#include "hal/serial.hpp"
#include "terminal.hpp"

#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>

namespace HAL {

static termios old_termios;
static termios raw_termios;
static bool have_tty = false;

static void RestoreTerminal()
{
    if (have_tty)
        tcsetattr(STDIN_FILENO, TCSANOW, &old_termios);
}

// Terminal hooks (async-signal-safe: tcsetattr only)
static void SuspendHook()
{
    RestoreTerminal();
}

static void ResumeHook()
{
    if (!have_tty)
        return;

    // After `bg`, we are in a background process group and tcsetattr would
    // raise SIGTTOU and stop us again. Block it for the duration of the call.
    sigset_t block, prev;
    sigemptyset(&block);
    sigaddset(&block, SIGTTOU);
    sigprocmask(SIG_BLOCK, &block, &prev);
    tcsetattr(STDIN_FILENO, TCSANOW, &raw_termios);
    sigprocmask(SIG_SETMASK, &prev, nullptr);
}

void Serial::Setup()
{
    if (have_tty || !isatty(STDIN_FILENO))
        return;                      // pipeline: leave stdin as-is

    if (tcgetattr(STDIN_FILENO, &old_termios) != 0)
        return;

    raw_termios = old_termios;
    raw_termios.c_lflag &= ~(ICANON | ECHO);   // ISIG stays on: Ctrl+C / Ctrl+Z work
    raw_termios.c_cc[VMIN] = 1;
    raw_termios.c_cc[VTIME] = 0;

    tcsetattr(STDIN_FILENO, TCSANOW, &raw_termios);
    have_tty = true;

    std::atexit(RestoreTerminal);
    Terminal::AddHooks(SuspendHook, ResumeHook);
}

size_t Serial::Write(uint8_t byte)
{
    return ::write(STDOUT_FILENO, &byte, 1) == 1 ? 1 : 0;
}

size_t Serial::Write(const uint8_t *buffer, size_t size)
{
    return ::write(STDOUT_FILENO, buffer, size);
}

bool Serial::AvailableForWrite()
{
    return true;
}

bool Serial::Available()
{
    fd_set set;
    FD_ZERO(&set);
    FD_SET(STDIN_FILENO, &set);

    timeval timeout{};
    return select(STDIN_FILENO + 1, &set, nullptr, nullptr, &timeout) > 0;
}

char Serial::Read()
{
    char c;
    return ::read(STDIN_FILENO, &c, 1) == 1 ? c : '\0';
}

} // namespace HAL
