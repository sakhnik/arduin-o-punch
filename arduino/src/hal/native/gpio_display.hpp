#pragma once

#include <cstdint>
#include <map>
#include <mutex>

namespace HAL {

// Pins a live GPIO status panel to the bottom of the terminal (ANSI scroll region)
// while normal stdout output keeps scrolling underneath it.
// When stdout is not a terminal (pipe, redirect, CI) every call is a no-op.
class GpioDisplay {
public:
    enum class Mode : uint8_t { Input, Output, InputPullup };

    static GpioDisplay &Instance();

    // True if stdout is a terminal (the panel may still hide itself if the window is too small).
    bool Enabled() const;

    // Thread-safe. No-ops when !Enabled().
    void SetMode(int pin, Mode mode);
    void SetLevel(int pin, bool high);
    void Refresh();   // redraw now; also handles terminal resize / resume after Ctrl+Z

    GpioDisplay(const GpioDisplay &) = delete;
    GpioDisplay &operator=(const GpioDisplay &) = delete;

private:
    GpioDisplay();
    ~GpioDisplay() = default;

    struct Pin {
        Mode mode = Mode::Input;
        bool high = false;
    };

    static void Shutdown();          // atexit handler

    void QueryTerminal();            // rows/cols
    void ApplyLayout(int height);    // install scroll region
    void Draw();                     // paint panel
    void UpdateLocked();

    mutable std::mutex m_mutex;
    std::map<int, Pin> m_pins;
    bool m_tty = false;
    bool m_active = false;   // scroll region currently installed
    int m_rows = 24;
    int m_cols = 80;
    int m_height = 0;        // panel height in lines
};

} // namespace HAL
