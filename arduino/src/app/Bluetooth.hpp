#pragma once

class OutMux;
class Settings;
class Shell;

class Bluetooth
{
public:
    static constexpr const char *SHELL_SERVICE_UUID = "16404bac-eab0-422c-955f-fb13799c00fa";
    static constexpr const char *SHELL_STDIN_UUID   = "16404bac-eab1-422c-955f-fb13799c00fa";
    static constexpr const char *SHELL_STDOUT_UUID  = "16404bac-eab2-422c-955f-fb13799c00fa";
    static constexpr const char *USER_DESC_UUID     = "00002901-0000-1000-8000-00805f9b34fb";

    Bluetooth(OutMux &, Settings &, Shell &);
    ~Bluetooth();

    void Setup();
    void SwitchOn();
    void SwitchOff();
    unsigned GetInactivitySeconds();

private:
    void *_impl = nullptr;
};
