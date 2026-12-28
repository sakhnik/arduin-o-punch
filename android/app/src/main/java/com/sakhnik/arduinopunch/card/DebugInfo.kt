package com.sakhnik.arduinopunch.card

import java.nio.ByteBuffer
import java.nio.ByteOrder

data class DebugInfo(
    val version: Int,
    val bootCount: Int,
    val lastResetReason: String,
    val timeStats: IntArray,
    // Typical current (mA) per mode, as reported by the station
    val currents: DoubleArray,
    // Short platform identifier: esp, nrf, native
    val platform: String,
    // Battery voltage in mV, null if the station can't measure it
    val batteryMv: Int? = null
) {

    companion object {
        private val LEGACY_CURRENTS = doubleArrayOf(20.0, 10.0, 100.0, 100.0, 0.05)

        fun parse(data: ByteArray): DebugInfo {
            val buffer = ByteBuffer.wrap(data).order(ByteOrder.LITTLE_ENDIAN)

            require(data.size >= 3) {
                "DebugInfo header is incomplete"
            }

            val size = buffer.short.toInt() and 0xFFFF
            require(size in 3..data.size) {
                "Invalid DebugInfo size=$size expected=${data.size}"
            }

            val version = buffer.get().toInt() and 0xFF

            val count = 5

            if (version == 0) {
                // Original fixed layout (ESP32 stations):
                // size(2) version(1) bootCount(2) resetReason(1, esp_reset_reason_t) timeStats(4 * count)
                require(buffer.position() + 3 + count * 4 <= size) {
                    "DebugInfo is truncated"
                }
                val bootCount = buffer.short.toInt() and 0xFFFF
                val reason = buffer.get().toInt() and 0xFF
                val timeStats = IntArray(count) { buffer.int }
                return DebugInfo(version, bootCount, resetReasonText(reason), timeStats, LEGACY_CURRENTS.copyOf(), "esp")
            }

            // Version 1: size(2) version(1) timeStats(4 * count) currents(1 len + CSV)
            //            platform(1 len + string) bootCount(2) resetReason(1 len + string)
            require(buffer.position() + count * 4 + 1 <= size) {
                "DebugInfo is truncated"
            }
            val timeStats = IntArray(count) { buffer.int }

            val currentsLength = buffer.get().toInt() and 0xFF
            require(buffer.position() + currentsLength + 3 <= size) {
                "Invalid currents length"
            }
            val currentsBytes = ByteArray(currentsLength)
            buffer.get(currentsBytes)
            val values = currentsBytes.toString(Charsets.UTF_8).split(',')
                .map { it.trim().toDoubleOrNull() ?: 0.0 }
            val currents = DoubleArray(count) { values.getOrElse(it) { 0.0 } }

            require(buffer.position() + 1 <= size) { "DebugInfo is truncated" }
            val platformLength = buffer.get().toInt() and 0xFF
            require(buffer.position() + platformLength + 3 <= size) {
                "Invalid platform length"
            }
            val platformBytes = ByteArray(platformLength)
            buffer.get(platformBytes)
            val platform = platformBytes.toString(Charsets.UTF_8)

            val bootCount = buffer.short.toInt() and 0xFFFF

            val reasonLength = buffer.get().toInt() and 0xFF
            require(buffer.position() + reasonLength <= size) {
                "Invalid reset reason length"
            }

            val reasonBytes = ByteArray(reasonLength)
            buffer.get(reasonBytes)

            val lastResetReason = reasonBytes.toString(Charsets.UTF_8)

            // Optional trailing field: batteryMv(2, 0xFFFF = unknown)
            var batteryMv: Int? = null
            if (buffer.position() + 2 <= size) {
                val mv = buffer.short.toInt() and 0xFFFF
                if (mv != 0xFFFF) batteryMv = mv
            }

            return DebugInfo(version, bootCount, lastResetReason, timeStats, currents, platform, batteryMv)
        }
    }
}

private fun resetReasonText(r: Int): String = when (r) {
    0 -> "UNKNOWN"      // ESP_RST_UNKNOWN
    1 -> "POWERON"      // ESP_RST_POWERON
    2 -> "EXT"          // ESP_RST_EXT
    3 -> "SW"           // ESP_RST_SW
    4 -> "PANIC"        // ESP_RST_PANIC
    5 -> "INT_WDT"      // ESP_RST_INT_WDT
    6 -> "TASK_WDT"     // ESP_RST_TASK_WDT
    7 -> "WDT"          // ESP_RST_WDT
    8 -> "DEEPSLEEP"    // ESP_RST_DEEPSLEEP
    9 -> "BROWNOUT"     // ESP_RST_BROWNOUT
    10 -> "SDIO"        // ESP_RST_SDIO
    else -> "UNKNOWN($r)"
}

object DebugStatsFormatter {

    enum class Mode {
        Active, Eco, BLE, WiFi, Sleep
    }

    private fun toMah(seconds: Int, current: Double): Double {
        return current * seconds / 3600.0
    }

    fun format(info: DebugInfo): List<String> {

        val lines = mutableListOf<String>()

        // -------------------------
        // HEADER
        // -------------------------
        lines += "Version: ${info.version}"
        lines += "Platform: ${info.platform}"
        lines += "Boot count: ${info.bootCount}"
        lines += "Reset reason: ${info.lastResetReason}"
        info.batteryMv?.let { lines += "Battery: %.2f V".format(it / 1000.0) }
        lines += ""

        // -------------------------
        // STATS
        // -------------------------
        val snapshot = info.timeStats

        var totalTime = 0
        var totalEnergy = 0.0

        fun line(label: String, mode: Mode, time: Int): String {
            val cur = info.currents[mode.ordinal]
            totalTime += time
            val mah = toMah(time, cur)
            totalEnergy += mah

            val h = time / 3600
            val m = (time / 60) % 60
            val s = time % 60

            return "%-7s %8d (%02d:%02d:%02d) %6.1f mAh".format(
                label, time, h, m, s, mah
            )
        }

        lines += line("Active:", Mode.Active, snapshot[0])
        lines += line("Eco:",    Mode.Eco,    snapshot[1])
        lines += line("BLE:",    Mode.BLE,    snapshot[2])
        lines += line("WiFi:",   Mode.WiFi,   snapshot[3])
        lines += line("Sleep:",  Mode.Sleep,  snapshot[4])

        val avgCurrent = if (totalTime > 0)
            totalEnergy * 3600.0 / totalTime
        else 0.0

        val h = totalTime / 3600
        val m = (totalTime / 60) % 60
        val s = totalTime % 60

        lines += ""
        lines += "Total:   %8d (%02d:%02d:%02d) %.1f mAh  I≈%.2f mA".format(
            totalTime, h, m, s, totalEnergy, avgCurrent
        )

        return lines
    }
}
