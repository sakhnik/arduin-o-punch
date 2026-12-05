package com.sakhnik.arduinopunch.card

import java.nio.ByteBuffer
import java.nio.ByteOrder

data class DebugInfo(
    val version: Int,
    val bootCount: Int,
    val lastResetReason: String,
    val timeStats: IntArray
) {

    companion object {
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

            // Time stats
            val count = 5
            require(buffer.position() + count * 4 + 5 <= size) {
                "DebugInfo is truncated"
            }

            val timeStats = IntArray(count) { buffer.int }

            // Boot log
            val bootCount = buffer.short.toInt() and 0xFFFF

            val reasonLength = buffer.get().toInt() and 0xFF
            require(buffer.position() + reasonLength <= size) {
                "Invalid reset reason length"
            }

            val reasonBytes = ByteArray(reasonLength)
            buffer.get(reasonBytes)

            val lastResetReason = reasonBytes.toString(Charsets.UTF_8)

            return DebugInfo(version, bootCount, lastResetReason, timeStats)
        }
    }
}

object DebugStatsFormatter {

    enum class Mode {
        Active, Eco, BLE, WiFi, Sleep
    }

    private fun current(mode: Mode): Double = when (mode) {
        Mode.Active -> 20.0
        Mode.Eco -> 10.0
        Mode.BLE -> 100.0
        Mode.WiFi -> 100.0
        Mode.Sleep -> 0.05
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
        lines += "Boot count: ${info.bootCount}"
        lines += "Reset reason: ${info.lastResetReason}"
        lines += ""

        // -------------------------
        // STATS
        // -------------------------
        val snapshot = info.timeStats

        var totalTime = 0
        var totalEnergy = 0.0

        fun line(label: String, mode: Mode, time: Int): String {
            val cur = current(mode)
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
