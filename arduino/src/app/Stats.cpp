#include "Stats.hpp"
#include "OutMux.hpp"
#include <cstdio>
#include <cstdlib>

void Stats::Print(OutMux &outMux)
{
    outMux.Print("platform=");
    outMux.Println(platform.c_str());
    outMux.Print("bootCount=");
    outMux.Println(bootCount);
    outMux.Print("lastReset=");
    outMux.Println(lastResetReason.c_str());

    if (batteryMv >= 0) {
        outMux.Print("battery=");
        char buf[16];
        snprintf(buf, sizeof(buf), "%d.%02d V", batteryMv / 1000, (batteryMv % 1000) / 10);
        outMux.Println(buf);
    }

    DumpTimeStats(outMux);
}

void Stats::DumpTimeStats(OutMux &outMux)
{
    auto toMAH = [](uint32_t s, float current)  {
        return current * s / (60 * 60);
    };

    using Mode = OperationMode;
    float curs[static_cast<size_t>(Mode::Count)] = {};
    {
        const char *p = currents.c_str();
        for (auto &c : curs) {
            char *end;
            c = strtof(p, &end);
            if (end == p)
                break;
            p = *end == ',' ? end + 1 : end;
        }
    }
    auto cur = [&](Mode m) { return curs[static_cast<size_t>(m)]; };

    uint32_t totalTime = 0;
    float totalEnergy = 0;

    auto printLine = [&](uint32_t time, float current) {
        totalTime += time;
        auto mah = toMAH(time, current);
        totalEnergy += mah;
        char line[64];
        snprintf(line, sizeof(line), "%8lu (%4lu:%02lu:%02lu) %6.1f mAh",
                 static_cast<unsigned long>(time),
                 static_cast<unsigned long>(time / (60 * 60)),
                 static_cast<unsigned long>((time / 60) % 60),
                 static_cast<unsigned long>(time % 60),
                 mah);
        outMux.Print(line);
    };

    outMux.Print("Active: ");
    printLine(timeStats[static_cast<size_t>(Mode::Active)], cur(Mode::Active));
    outMux.Println();
    outMux.Print("Eco:    ");
    printLine(timeStats[static_cast<size_t>(Mode::Eco)], cur(Mode::Eco));
    outMux.Println();
    outMux.Print("BLE:    ");
    printLine(timeStats[static_cast<size_t>(Mode::BLE)], cur(Mode::BLE));
    outMux.Println();
    outMux.Print("WiFi:   ");
    printLine(timeStats[static_cast<size_t>(Mode::WiFi)], cur(Mode::WiFi));
    outMux.Println();
    outMux.Print("Sleep:  ");
    printLine(timeStats[static_cast<size_t>(Mode::Sleep)], cur(Mode::Sleep));
    outMux.Println();
    auto avgCur = totalEnergy * (60 * 60) / totalTime;
    outMux.Print("Total:  ");
    printLine(totalTime, avgCur);
    outMux.Print("  I ~ ");
    char buf[32];
    sprintf(buf, "%.2f", avgCur);
    outMux.Print(buf);
    outMux.Println(" mA");
}
