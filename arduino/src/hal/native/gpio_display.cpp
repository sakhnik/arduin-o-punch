#include "gpio_display.hpp"
#include "terminal.hpp"

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/ioctl.h>
#include <unistd.h>

namespace HAL {

namespace {

constexpr int kCellWidth = 10;   // "NN MOD x" + gap
constexpr int kMinFreeRows = 4;  // rows left for the scrolling area

// Shared with signal handlers
volatile std::sig_atomic_t g_resized = 1;   // 1 = size unknown / layout must be rebuilt
std::atomic<int> g_panelHeight{0};          // 0 = no panel installed
std::atomic<int> g_termRows{24};

void WriteAll(const char *p, size_t left)
{
    while (left > 0) {
        ssize_t n = ::write(STDOUT_FILENO, p, left);
        if (n <= 0)
            return;
        p += n;
        left -= static_cast<size_t>(n);
    }
}

void WriteAll(const std::string &s) { WriteAll(s.data(), s.size()); }

// ---- async-signal-safe helpers (no snprintf / allocation) ----
char *AppendStr(char *p, const char *s)
{
    while (*s)
        *p++ = *s++;
    return p;
}

char *AppendInt(char *p, int v)
{
    char tmp[12];
    int n = 0;
    do { tmp[n++] = char('0' + v % 10); v /= 10; } while (v > 0);
    while (n > 0)
        *p++ = tmp[--n];
    return p;
}

// Removes the bottom panel and the scroll region. Safe to call from signal handlers
// and idempotent (does nothing if no panel is installed).
void RestoreScreen()
{
    int h = g_panelHeight.exchange(0);
    if (h <= 0)
        return;
    h = std::min(h, 200);

    int rows = g_termRows.load();
    h = std::min(h, rows);
    int top = rows - h + 1;                            // first panel row (bottom-anchored)

    char buf[2048];
    char *p = buf;
    p = AppendStr(p, "\x1b[r\x1b[0m\x1b[");            // reset region + colours
    p = AppendInt(p, top);
    p = AppendStr(p, ";1H");                           // go to panel top
    for (int i = 0; i < h; ++i)
        p = AppendStr(p, "\x1b[2K\x1b[B");             // clear line, move down
    p = AppendStr(p, "\x1b[");
    p = AppendInt(p, top);
    p = AppendStr(p, ";1H");                           // cursor right below the scrolled output
    WriteAll(buf, static_cast<size_t>(p - buf));
}

void SuspendHook() { RestoreScreen(); }
void ResumeHook()  { g_resized = 1; }    // re-query size and rebuild layout on next update
void OnWinch(int)  { g_resized = 1; }

const char *ModeName(GpioDisplay::Mode m)
{
    switch (m) {
    case GpioDisplay::Mode::Output:      return "OUT";
    case GpioDisplay::Mode::InputPullup: return "PUP";
    default:                             return "IN ";
    }
}

} // namespace

GpioDisplay &GpioDisplay::Instance()
{
    // Intentionally leaked: the atexit handler must be able to use it safely.
    static GpioDisplay *inst = new GpioDisplay;
    return *inst;
}

GpioDisplay::GpioDisplay()
{
    const char *term = std::getenv("TERM");
    m_tty = ::isatty(STDOUT_FILENO) == 1 && !(term && std::strcmp(term, "dumb") == 0);
    if (!m_tty)
        return;

    QueryTerminal();
    g_resized = 0;

    struct sigaction sa{};
    sa.sa_handler = OnWinch;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigaction(SIGWINCH, &sa, nullptr);

    Terminal::AddHooks(SuspendHook, ResumeHook);
    std::atexit(&GpioDisplay::Shutdown);
}

bool GpioDisplay::Enabled() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_tty;
}

void GpioDisplay::QueryTerminal()
{
    winsize ws{};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_row > 0 && ws.ws_col > 0) {
        m_rows = ws.ws_row;
        m_cols = ws.ws_col;
    }
    g_termRows = m_rows;
}

void GpioDisplay::SetMode(int pin, Mode mode)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_tty)
        return;

    auto [it, inserted] = m_pins.try_emplace(pin);
    bool changed = inserted || it->second.mode != mode;
    it->second.mode = mode;

    if (!changed && m_active && !g_resized)
        return;
    UpdateLocked();
}

void GpioDisplay::SetLevel(int pin, bool high)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_tty)
        return;

    auto [it, inserted] = m_pins.try_emplace(pin);
    bool changed = inserted || it->second.high != high;
    it->second.high = high;

    if (!changed && m_active && !g_resized)
        return;
    UpdateLocked();
}

void GpioDisplay::Refresh()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_tty)
        return;
    UpdateLocked();
}

void GpioDisplay::UpdateLocked()
{
    if (g_resized) {
        g_resized = 0;
        QueryTerminal();
        m_active = false;   // force re-layout (resize or resume from suspend)
    }

    int perLine = std::max(1, m_cols / kCellWidth);
    int lines = static_cast<int>((m_pins.size() + perLine - 1) / perLine);
    int height = 1 + lines + 1;   // header + pin rows + separator

    if (m_rows - height < kMinFreeRows) {
        // Terminal too small: drop the panel, keep plain output.
        if (m_active || g_panelHeight.load() != 0) {
            WriteAll("\x1b[r");
            g_panelHeight = 0;
            m_active = false;
            m_height = 0;
        }
        return;
    }

    if (!m_active || height != m_height)
        ApplyLayout(height);

    Draw();
}

void GpioDisplay::ApplyLayout(int height)
{
    std::string s;
    char buf[32];
    auto goTo = [&](int row) {
        std::snprintf(buf, sizeof buf, "\x1b[%d;1H", row);
        s += buf;
    };

    if (m_active && height > m_height) {
        // Panel grows: the old scroll region is still installed. Scroll just that
        // region up by the extra lines so the existing panel is not disturbed.
        goTo(m_rows - m_height);
        s.append(static_cast<size_t>(height - m_height), '\n');
    } else if (m_active) {
        // Panel shrinks: wipe the old panel area.
        s += "\x1b[r";
        goTo(m_rows - m_height + 1);
        s += "\x1b[J";
    } else {
        // First layout / after resize / after resume: scroll the whole screen up
        // to make room at the bottom (old lines move into scrollback).
        s += "\x1b[r";
        goTo(m_rows);
        s.append(static_cast<size_t>(height), '\n');
    }

    // Scroll region = everything above the panel; park the cursor at its bottom.
    std::snprintf(buf, sizeof buf, "\x1b[1;%dr", m_rows - height);
    s += buf;
    goTo(m_rows - height);

    WriteAll(s);
    m_height = height;
    m_active = true;
    g_panelHeight = height;
}

void GpioDisplay::Draw()
{
    int perLine = std::max(1, m_cols / kCellWidth);
    int top = m_rows - m_height + 1;      // separator row; header and pins follow
    std::string s = "\x1b" "7";           // save cursor
    char buf[96];

    // Separator (top edge of the panel)
    std::snprintf(buf, sizeof buf, "\x1b[%d;1H\x1b[2m", top);
    s += buf;
    s.append(static_cast<size_t>(m_cols), '-');
    s += "\x1b[0m";

    // Header
    std::snprintf(buf, sizeof buf, "\x1b[%d;1H\x1b[7m GPIO \x1b[0m\x1b[K", top + 1);
    s += buf;

    // Pins
    int row = top + 2;
    int col = 0;
    std::snprintf(buf, sizeof buf, "\x1b[%d;1H", row);
    s += buf;

    for (const auto &[num, pin] : m_pins) {
        std::snprintf(buf, sizeof buf, "%2d %s %s%s\x1b[0m  ",
                      num, ModeName(pin.mode),
                      pin.high ? "\x1b[32m" : "\x1b[90m",
                      pin.high ? "\xE2\x97\x8F" : "\xE2\x97\x8B");  // filled / empty circle
        s += buf;
        if (++col == perLine) {
            s += "\x1b[K";
            col = 0;
            if (++row <= m_rows) {
                std::snprintf(buf, sizeof buf, "\x1b[%d;1H", row);
                s += buf;
            }
        }
    }
    if (col != 0)
        s += "\x1b[K";

    s += "\x1b" "8";              // restore cursor
    WriteAll(s);                  // single write -> not interleaved with Serial output
}

void GpioDisplay::Shutdown()
{
    GpioDisplay &d = Instance();
    std::lock_guard<std::mutex> lock(d.m_mutex);
    RestoreScreen();
    d.m_active = false;
    d.m_height = 0;
}

} // namespace HAL
