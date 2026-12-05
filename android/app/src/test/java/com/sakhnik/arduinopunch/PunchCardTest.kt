package com.sakhnik.arduinopunch

import android.content.Context
import com.sakhnik.arduinopunch.card.IMifare
import com.sakhnik.arduinopunch.card.Punch
import com.sakhnik.arduinopunch.card.PunchCard
import junit.framework.TestCase.assertEquals
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test
import org.mockito.Mockito
import java.io.BufferedReader
import java.io.File
import java.io.InputStreamReader
import java.io.OutputStreamWriter
import java.util.Arrays
import kotlin.random.Random

class PunchCardTest {

    private val context: Context = Mockito.mock(Context::class.java)

    class TestMifare : IMifare {
        private val blocks: ArrayList<ByteArray> = ArrayList()
        private val defKey = ByteArray(6) { _ -> 0xff.toByte() }
        private var authSector = -1
        // Schedule subsequent writes to fail this many times
        private var failDelay = 0
        private var failWrites = 0

        init {
            repeat(blockCount) {
                blocks.add(ByteArray(16))
            }
            repeat(sectorCount) {
                defKey.copyInto(blocks[it * 4 + 3])
            }
        }

        fun setFailWrites(delay: Int, count: Int) {
            failDelay = delay
            failWrites = count
        }

        fun getFailWrites(): Int {
            return failWrites
        }

        override val sectorCount: Int
            get() = 16

        override val blockCount: Int
            get() = 64

        override fun blockToSector(blockIndex: Int): Int {
            return blockIndex / 4
        }

        override val keyDefault: ByteArray
            get() = defKey

        override fun authenticateSectorWithKeyA(sectorIndex: Int, key: ByteArray?): Boolean {
            val bytes = blocks[sectorIndex * 4 + 3]
            repeat(6) {
                if ((key as ByteArray)[it] != bytes[it]) {
                    return false
                }
            }
            authSector = sectorIndex
            return true
        }

        override fun readBlock(blockIndex: Int): ByteArray {
            if (authSector != blockToSector(blockIndex)) {
                throw RuntimeException("Auth failure")
            }

            val data = blocks[blockIndex].copyOf()
            // Simulate unreadable Key A in sector trailers.
            if (blockIndex % 4 == 3) {
                data.fill(0, 0, 6)
            }

            return data
        }

        override fun writeBlock(blockIndex: Int, data: ByteArray) {
            if (authSector != blockToSector(blockIndex)) {
                throw RuntimeException("Auth failure")
            }
            if (failWrites > 0) {
                if (failDelay == 0) {
                    // Mimic the behaviour of some cheap cards than can lose data
                    Arrays.fill(blocks[blockIndex], 0xff.toByte())
                    --failWrites
                    throw RuntimeException("Timeout")
                } else {
                    --failDelay
                }
            }
            data.copyInto(blocks[blockIndex])
        }
    }

    companion object {
        val TEST_KEY = byteArrayOf(0x12, 0x34, 0x56, 0x78, 0x90.toByte(), 0xab.toByte())
    }

    @Test
    fun prepareReset() {
        val mifare = TestMifare()
        val punchCard = PunchCard(mifare, TEST_KEY, context)
        punchCard.format(12345, listOf())
        assertEquals(12345, punchCard.readOut().cardNumber)
        punchCard.reset(listOf(TEST_KEY))
    }

    @Test
    fun punch() {
        val mifare = TestMifare()
        val punchCard = PunchCard(mifare, TEST_KEY, context)
        punchCard.format(42, listOf())
        assertEquals(0, punchCard.readOut().punches.size)
        val punches = listOf(Punch(31, 100), Punch(32, 130), Punch(33, 221))
        for (i in punches.indices) {
            punchCard.punch(punches[i])
            val readOut = punchCard.readOut().punches
            assertEquals(i + 1, readOut.size)
            assertEquals(punches[i], readOut[i])
        }

        val readOut = punchCard.readOut()
        assertEquals(punches.size, readOut.punches.size)
        assertEquals(punches, readOut.punches)

        punchCard.reset(listOf(TEST_KEY))
    }

    @Test
    fun punchStart() {
        val mifare = TestMifare()
        val punchCard = PunchCard(mifare, TEST_KEY, context)
        punchCard.format(123, listOf())
        assertEquals(0, punchCard.readOut().punches.size)

        punchCard.punch(Punch(PunchCard.START_STATION, 1000))
        val readOut1 = punchCard.readOut().punches
        assertEquals(1, readOut1.size)
        assertEquals(Punch(PunchCard.START_STATION, 1000), readOut1[0])

        punchCard.punch(Punch(PunchCard.START_STATION, 2000))
        val readOut2 = punchCard.readOut().punches
        assertEquals(1, readOut2.size)
        assertEquals(Punch(PunchCard.START_STATION, 2000), readOut2[0])

        punchCard.punch(Punch(31, 2100))
        val readOut3 = punchCard.readOut().punches
        assertEquals(2, readOut3.size)
        assertEquals(Punch(PunchCard.START_STATION, 2000), readOut3[0])
        assertEquals(Punch(31, 2100), readOut3[1])

        punchCard.punch(Punch(PunchCard.START_STATION, 3000))
        val readOut4 = punchCard.readOut().punches
        assertEquals(3, readOut4.size)
        assertEquals(Punch(PunchCard.START_STATION, 2000), readOut4[0])
        assertEquals(Punch(31, 2100), readOut4[1])
        assertEquals(Punch(PunchCard.START_STATION, 3000), readOut4[2])

        punchCard.punch(Punch(PunchCard.START_STATION, 3300))
        val readOut5 = punchCard.readOut().punches
        assertEquals(3, readOut5.size)
        assertEquals(Punch(PunchCard.START_STATION, 2000), readOut5[0])
        assertEquals(Punch(31, 2100), readOut5[1])
        assertEquals(Punch(PunchCard.START_STATION, 3300), readOut5[2])
    }

    @Test
    fun punchAsynchronous() {
        val mifare = TestMifare()
        val punchCard = PunchCard(mifare, TEST_KEY, context)
        punchCard.format(42, listOf())
        assertEquals(0, punchCard.readOut().punches.size)
        // Stations could potentially be not synchronized, the timestamps can go down occasionally.
        val punches = listOf(Punch(31, 200), Punch(32, 130), Punch(33, 100))
        for (i in punches.indices) {
            punchCard.punch(punches[i])
            val readOut = punchCard.readOut().punches
            assertEquals(i + 1, readOut.size)
            assertEquals(punches[i], readOut[i])
        }

        val readOut = punchCard.readOut()
        assertEquals(punches.size, readOut.punches.size)
        assertEquals(punches, readOut.punches)

        punchCard.reset(listOf(TEST_KEY))
    }

    @Test
    fun maxPunches() {
        val mifare = TestMifare()
        val punchCard = PunchCard(mifare, TEST_KEY, context)

        (0 until 16).forEach { _ ->
            // Test repetitive formatting doesn't corrupt the card
            punchCard.format(42, listOf(TEST_KEY))

            val testPunch = {i: Int ->
                Punch(
                    i + PunchCard.START_STATION,
                    (10000 + i * 100).toLong()
                )
            }

            val maxPunches = punchCard.getMaxPunches(mifare)
            for (i in 0 until maxPunches) {
                punchCard.punch(testPunch(i))
                val readOut = punchCard.readOut().punches
                assertEquals(i + 1, readOut.size)
                for (j in 0 .. i) {
                    assertEquals(testPunch(j), readOut[j])
                }
            }
            // No more space
            assertThrows(RuntimeException::class.java) {
                punchCard.punch(Punch(31, 65000))
            }

            val readOut = punchCard.readOut()
            for (i in 0 until maxPunches) {
                assertEquals(testPunch(i), readOut.punches[i])
            }
        }

        punchCard.reset(listOf(TEST_KEY))
    }

    @Test
    fun maxRepeatedPunches() {
        val mifare = TestMifare()
        val punchCard = PunchCard(mifare, TEST_KEY, context)

        // Test repetitive formatting doesn't corrupt the card
        punchCard.format(42, listOf(TEST_KEY))

        val testPunch = {i: Int -> Punch(i + PunchCard.START_STATION, (10000 + i * 100).toLong()) }

        val maxPunches = punchCard.getMaxPunches(mifare)
        for (i in 0 until maxPunches) {
            punchCard.punch(testPunch(i))
            // Only the first timestamp counts for the rest of the stations
            if (i > 0) {
                val p = testPunch(i)
                p.timestamp += 100
                punchCard.punch(p)
            }
            val readOut = punchCard.readOut().punches
            assertEquals(i + 1, readOut.size)
        }
        // No more space
        assertThrows(RuntimeException::class.java) {
            punchCard.punch(Punch(31, 65000))
        }

        val readOut = punchCard.readOut()
        for (i in 0 until maxPunches) {
            assertEquals(testPunch(i), readOut.punches[i])
        }

        punchCard.reset(listOf(TEST_KEY))
    }

    @Test
    fun prepareWithPreviousKeys() {
        val mifare = TestMifare()
        val key2 = byteArrayOf(0x11, 0x22, 0x33, 0x44, 0x55, 0x66)
        PunchCard(mifare, TEST_KEY, context).format(42, listOf())
        val punchCard2 = PunchCard(mifare, key2, context)
        punchCard2.format(1234, listOf(key2, TEST_KEY))
        assertThrows(RuntimeException::class.java) {
            // Mind the cached authSector in PunchCard
            PunchCard(mifare, TEST_KEY, context).punch(Punch(31, 123.toLong()))
        }
        assertThrows(RuntimeException::class.java) {
            PunchCard(mifare, TEST_KEY, context).readOut()
        }
        punchCard2.punch(Punch(32, 123.toLong()))
        val readOut = punchCard2.readOut()
        assertEquals(1234, readOut.cardNumber)
        assertEquals(1, readOut.punches.size)
        assertEquals(Punch(32, 123.toLong()), readOut.punches[0])

        assertThrows(RuntimeException::class.java) {
            PunchCard(mifare, TEST_KEY, context).reset(listOf())
        }
        punchCard2.reset(listOf(key2, TEST_KEY))
    }

    @Test
    fun recoverFromFailedWrite() {
        // Some cheap cards may lose data when timeout occurs. The puncher should
        // be resilient and never lose ability to continue punching even after
        // occasional data loss in one block because of unsuccessful write operation.
        repeat(2) {
            val mifare = TestMifare()
            val punchCard = PunchCard(mifare, TEST_KEY, context)
            punchCard.format(42, listOf())
            assertEquals(0, punchCard.readOut().punches.size)

            val testPunch =
                { i: Int -> Punch(i + PunchCard.START_STATION, (10000 + i * 100).toLong()) }

            val punchCount = Random.nextInt(punchCard.getMaxPunches(mifare))
            for (i in 0 until punchCount) {
                while (true) {
                    var exceptionAnticipated = false
                    try {
                        if (Random.nextInt(0, 100) < 10) {
                            mifare.setFailWrites(Random.nextInt(0, 4), Random.nextInt(0, 4))
                        }
                        if (mifare.getFailWrites() > 0) {
                            exceptionAnticipated = true
                        }
                        punchCard.punch(testPunch(i))

                        val readOut = punchCard.readOut()
                        assertEquals(i + 1, readOut.punches.size)
                        break
                    } catch (_: Exception) {
                        assertTrue(exceptionAnticipated)
                    }
                }
            }

            while (true) {
                try {
                    val readOut = punchCard.readOut()
                    assertEquals(punchCount, readOut.punches.size)
                    for (i in 0 until punchCount) {
                        assertEquals(testPunch(i), readOut.punches[i])
                    }
                    punchCard.reset(listOf(TEST_KEY))
                    break
                } catch (_: Exception) {
                    // There may be scheduled outstanding failures when recovering the header
                }
            }
        }
    }

    @Test
    fun multipleFormat() {
        val mifare = TestMifare()
        val punchCard = PunchCard(mifare, TEST_KEY, context)

        fun testPunch(i: Int, j: Int) =
            Punch(11 + i + j, (100 + i + j).toLong())

        fun cardId(i: Int) = 1000 + i

        for (i in 1 until 100) {
            punchCard.format(cardId(i), listOf(TEST_KEY))

            repeat(i) { j ->
                punchCard.punch(testPunch(i, j))
            }

            // Verify latest run
            val latest = punchCard.readOut()
            assertEquals(cardId(i), latest.cardNumber)
            assertEquals(i, latest.punches.size)
            repeat(i) { j ->
                assertEquals(testPunch(i, j), latest.punches[j])
            }

            // Verify history
            val allRuns = punchCard.readOut(100)

            assertTrue(allRuns.size <= i)

            for (j in allRuns.indices) {
                val n = i - j
                val run = allRuns[j]

                assertEquals(cardId(n), run.cardNumber)
                assertEquals(n, run.punches.size)

                repeat(n) { k ->
                    assertEquals(testPunch(n, k), run.punches[k])
                }
            }
        }

        punchCard.reset(listOf(TEST_KEY))
    }

    private fun fromHex(hex: String): ByteArray {
        return hex.chunked(2) { it.toString().toInt(16).toByte() }.toByteArray()
    }

    private fun toHex(bytes: ByteArray): String {
        return bytes.joinToString("") { "%02X".format(it) }
    }

    @Test
    fun testArduinoPuncher() {
        val aopCliPath = "/tmp/aop-build/aop-cli"
        val aopCli = File(aopCliPath)
        if (!aopCli.exists() || !aopCli.canExecute()) {
            val rootDir = System.getProperty("user.dir")
            val process = ProcessBuilder(listOf(File(rootDir, "../../arduino/lib/aop/test.sh").path, "--skip-tests"))
                .redirectErrorStream(true)
                .start()

            val inputReader = BufferedReader(InputStreamReader(process.inputStream))
            var line: String?
            while (inputReader.readLine().also { line = it } != null) {
                println(line)
            }

            val exitCode = process.waitFor()
            assertEquals(0, exitCode)
        }

        val mifare = TestMifare()
        val punchCard0 = PunchCard(mifare, TEST_KEY, context)
        punchCard0.format(42, listOf())
        assertEquals(0, punchCard0.readOut().punches.size)

        val process = ProcessBuilder(listOf("/tmp/aop-build/aop-cli"))
            .redirectOutput(ProcessBuilder.Redirect.PIPE)
            .redirectError(ProcessBuilder.Redirect.PIPE)
            .start()

        OutputStreamWriter(process.outputStream).use { writer ->
            BufferedReader(InputStreamReader(process.inputStream)).use { reader ->

                val authRequest = """^A (\d+) (.*)""".toRegex()
                val readRequest = """^R (\d+)""".toRegex()
                val writeRequest = """^W (\d+) (.*)""".toRegex()

                val getResponse: () -> String = {
                    var line: String
                    while (reader.readLine().also { line = it } != null) {
                        if (line.startsWith("OK") || line.startsWith("ERR")) {
                            break
                        }
                        val authMatchResult = authRequest.matchAt(line, 0)
                        if (authMatchResult != null) {
                            val (sector, keyHex) = authMatchResult.destructured
                            mifare.authenticateSectorWithKeyA(sector.toInt(), fromHex(keyHex))
                            writer.write("OK\n")
                            writer.flush()
                            continue
                        }
                        val readMatchResult = readRequest.matchAt(line, 0)
                        if (readMatchResult != null) {
                            val (blockIndex) = readMatchResult.destructured
                            val data = mifare.readBlock(blockIndex.toInt())
                            writer.write("OK ${toHex(data)}\n")
                            writer.flush()
                            continue
                        }
                        val writeMatchResult = writeRequest.matchAt(line, 0)
                        if (writeMatchResult != null) {
                            val (blockIndex, bytesHex) = writeMatchResult.destructured
                            mifare.writeBlock(blockIndex.toInt(), fromHex(bytesHex))
                            writer.write("OK\n")
                            writer.flush()
                            continue
                        }
                        break
                    }
                    line
                }

                writer.write("KEY ${toHex(TEST_KEY)}\n")
                writer.flush()
                assertEquals("OK", getResponse())

                val testPunch =
                    { i: Int -> Punch(i + PunchCard.START_STATION, (10000 + i * 100).toLong()) }

                val maxPunches = punchCard0.getMaxPunches(mifare)
                for (i in 0 until maxPunches) {
                    val punch = testPunch(i)
                    writer.write("PUNCH ${punch.station} ${punch.timestamp}\n")
                    writer.flush()
                    assertEquals("OK", getResponse())
                    val readOut = PunchCard(mifare, TEST_KEY, context).readOut()
                    assertEquals(i + 1, readOut.punches.size)
                    assertEquals(punch, readOut.punches[i])
                }

                val readOut = PunchCard(mifare, TEST_KEY, context).readOut()
                for (i in 0 until maxPunches) {
                    assertEquals(testPunch(i), readOut.punches[i])
                }

                writer.write("QUIT\n")
                writer.flush()
            }
        }

        process.waitFor()
    }
}
