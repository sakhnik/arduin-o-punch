package com.sakhnik.arduinopunch.card

import android.content.Context
import com.sakhnik.arduinopunch.R
import java.util.Arrays
import java.util.BitSet

class PunchCard(private val mifare: IMifare, private val key: ByteArray, private val context: Context) {
    private var authSector = -1

    companion object {
        const val INDEX_SECTOR = 0
        const val HEADER_BLOCK1 = 1
        const val HEADER_BLOCK2 = 2
        const val INDEX_KEY_BLOCK = 3

        // ID is written into KeyB
        const val ID_OFFSET = 10
        const val SECTOR_OFFSET = 12
        const val PREV_SECTOR_OFFSET = 13

        //const val CLEAR_STATION = 0
        const val CHECK_STATION = 1
        const val START_STATION = 10
        const val FINISH_STATION = 255

        const val DEBUG_CARD = 0xFFFF

        const val PUNCHES_PER_BLOCK = 4
        const val PUNCHES_PER_SECTOR = PUNCHES_PER_BLOCK * 3

        const val COUNT_OFFSET = 0
        const val STATION_OFFSET = 1
        const val TIME1_OFFSET = 5
        const val TIME2_OFFSET = 8

        // Default access bits that allow using KeyB for data
        val ACCESS_BITS = byteArrayOf(0xff.toByte(), 0x07.toByte(), 0x80.toByte())
    }

    init {
        assert(key.size == mifare.keyDefault.size)
    }

    fun getMaxPunches(mifare: IMifare): Int {
        // Beyond control blocks, the block 0 isn't usable (manufacturer data) and one is used for WAL duplication
        return (mifare.blockCount / 4 * 3 - 2) * PUNCHES_PER_BLOCK
    }

    private fun authenticate(sector: Int) {
        if (sector != authSector) {
            if (!mifare.authenticateSectorWithKeyA(sector, key)) {
                throw RuntimeException(context.getString(R.string.key_authentication_failure_to_sector, sector))
            }
            authSector = sector
        }
    }

    // If id isn't given, the previous id is kept (the card is cleared)
    fun format(newCardId: Int?, keysToTry: List<ByteArray>, progress: Progress = Procedure.NO_PROGRESS) {
        val procedure = Procedure()
        val goodKeys = ArrayList<ByteArray>()

        // Check and configure the card picking KeyA for all sectors
        procedure.add(mifare.sectorCount) { p ->
            pickKeyToSector(keysToTry, goodKeys, p)
        }

        var startSector = 1
        var prevStartSector = 1
        var cardId = 0

        // Configure KeyA, access bits and write card ID to KeyB
        procedure.add(mifare.sectorCount) { p ->
            writeNewKey(goodKeys, p)
        }

        procedure.add(5) { p ->
            authenticate(INDEX_SECTOR)

            val trailer = mifare.readBlock(INDEX_KEY_BLOCK) as ByteArray
            startSector = trailer[SECTOR_OFFSET].toInt() and 0xff
            prevStartSector = trailer[PREV_SECTOR_OFFSET].toInt() and 0xff
            cardId = getId(trailer)
            if (newCardId != null) {
                cardId = newCardId;
            }

            if (cardId == DEBUG_CARD || startSector !in 1 until mifare.sectorCount) {
                startSector = 1
                prevStartSector = 1
                return@add
            }

            val header = try {
                recoverHeader(startSector, 5, p)
            } catch (_: RuntimeException) {
                startSector = 1
                prevStartSector = 1
                return@add
            }

            val count = header[0].toInt() and 0xff
            if (count == 0)
                return@add

            prevStartSector = startSector

            var occupied = if (count < 5) 0 else (count - 1) / PUNCHES_PER_BLOCK

            fun nextSector(s: Int) =
                if (s + 1 == mifare.sectorCount) 1 else s + 1

            startSector = nextSector(startSector)
            while (occupied >= 3) {
                occupied -= 3
                startSector = nextSector(startSector)
            }
            if (occupied > 1)
                startSector = nextSector(startSector)
        }

        procedure.add(2) {
            writeSector(startSector, cardId, startSector, prevStartSector)
            writeSector(INDEX_SECTOR, cardId, startSector, prevStartSector)
        }

        procedure.add(3) { p ->
            clearPunches(startSector, p)
        }

        procedure.run(progress)
    }

    private fun writeSector(sector: Int, id: Int, startSector: Int, prevStartSector: Int) {
        authenticate(sector)

        val blockIndex = 3 + sector * 4
        val trailer = mifare.readBlock(blockIndex) as ByteArray

        key.copyInto(trailer)
        trailer[ID_OFFSET] = id.toByte()
        trailer[ID_OFFSET + 1] = (id shr 8).toByte()
        trailer[SECTOR_OFFSET] = startSector.toByte()
        trailer[PREV_SECTOR_OFFSET] = prevStartSector.toByte()

        mifare.writeBlock(blockIndex, trailer)
    }

    private fun clearPunches(startSector: Int, progress: Progress) {
        progress(0, 3)
        authenticate(startSector)
        val headerBlock1 = startSector * 4 + HEADER_BLOCK1
        val headerBlock2 = startSector * 4 + HEADER_BLOCK2
        progress(1, 3)
        val data = ByteArray(16) { 0xff.toByte() }
        data[0] = 0
        mifare.writeBlock(headerBlock1, data)
        progress(2, 3)
        mifare.writeBlock(headerBlock2, data)
    }

    private fun writeNewKey(keys: List<ByteArray>, progress: Progress) {
        for (sector in 0 until mifare.sectorCount) {
            progress(sector, mifare.sectorCount)

            if (!mifare.authenticateSectorWithKeyA(sector, keys[sector])) {
                throw RuntimeException(context.getString(R.string.no_known_key_for_sector, sector))
            }

            authSector = sector

            val blockIndex = 3 + 4 * sector
            val trailer = mifare.readBlock(blockIndex) as ByteArray

            var changed = false

            if (!trailer.copyOfRange(0, 6).contentEquals(key)) {
                key.copyInto(trailer)
                changed = true
            }

            if (!trailer.copyOfRange(6, 10).contentEquals(ACCESS_BITS)) {
                ACCESS_BITS.copyInto(trailer, 6)
                changed = true
            }

            if (changed) {
                mifare.writeBlock(blockIndex, trailer)
            }
        }
    }

    private fun pickKeyToSector(keysToTry: List<ByteArray>, goodKeys: MutableList<ByteArray>, progress: Progress) {
        for (sector in 0 until mifare.sectorCount) {
            progress(sector, mifare.sectorCount)
            // Try the previous sector's key first for better luck
            if (sector > 0 && mifare.authenticateSectorWithKeyA(sector, goodKeys[sector - 1])) {
                goodKeys.add(goodKeys[sector - 1])
            } else if (mifare.authenticateSectorWithKeyA(sector, mifare.keyDefault)) {
                goodKeys.add(mifare.keyDefault)
            } else if (mifare.authenticateSectorWithKeyA(sector, key)) {
                goodKeys.add(key)
            } else {
                val k = keysToTry.find {
                    mifare.authenticateSectorWithKeyA(sector, it)
                } ?: throw RuntimeException(
                    context.getString(R.string.no_known_key_for_sector, sector)
                )
                goodKeys.add(k)
            }
        }
    }

    fun reset(keysToTry: List<ByteArray>, progress: Progress = Procedure.NO_PROGRESS) {
        val procedure = Procedure()
        val goodKeys = ArrayList<ByteArray>()

        // Check and configure the card setting KeyA into all sectors
        procedure.add(mifare.sectorCount) { p ->
            pickKeyToSector(keysToTry, goodKeys, p)
        }

        procedure.add(mifare.sectorCount) { p ->
            val sectorCount = mifare.sectorCount
            // Restore the card to its pristine state
            for (sector in 0 until sectorCount) {
                p(sector, sectorCount)
                if (goodKeys[sector].contentEquals(mifare.keyDefault))
                    continue
                if (!mifare.authenticateSectorWithKeyA(sector, goodKeys[sector])) {
                    throw RuntimeException(context.getString(R.string.key_authentication_failure_to_sector, sector))
                }
                val blockIndex = 3 + 4 * sector
                val trailer = mifare.readBlock(blockIndex) as ByteArray
                mifare.keyDefault.copyInto(trailer)
                mifare.writeBlock(blockIndex, trailer)
            }
        }

        procedure.run(progress)
    }

    private fun getId(header: ByteArray): Int {
        return (header[ID_OFFSET].toInt() and 0xff) or ((header[ID_OFFSET + 1].toInt() and 0xff) shl 8)
    }

    private fun recoverHeader(startSector: Int, progressStages: Int, progress: Progress): ByteArray {
        val headerBlock1 = startSector * 4 + HEADER_BLOCK1
        val headerBlock2 = startSector * 4 + HEADER_BLOCK2

        // 2. read header 1
        progress(2, progressStages)
        authenticate(startSector)
        val header1 = mifare.readBlock(headerBlock1) as ByteArray
        // 3. read header 2
        progress(3, progressStages)
        val header2 = mifare.readBlock(headerBlock2) as ByteArray

        // 4. decide the right one
        // 4.1 write the missing one back
        progress(4, progressStages)
        val header1IsOk = header1[0].toInt() and 0xff != 0xff
        val header2IsOk = header2[0].toInt() and 0xff != 0xff
        if (!header1IsOk && !header2IsOk) {
            throw RuntimeException(context.getString(R.string.data_is_corrupted))
        }
        if (header1IsOk) {
            // Store the chosen copy to the other header block if required
            if (header1[0] != header2[0]) {
                mifare.writeBlock(headerBlock2, header1)
            }
            return header1
        }
        if (header1[0] != header2[0]) {
            mifare.writeBlock(headerBlock1, header2)
        }
        return header2
    }

    fun punch(newPunch: Punch, progress: Progress = Procedure.NO_PROGRESS) {
        val stages = 9
        progress(0, stages)

        // 1. read card id
        progress(1, stages)
        authenticate(INDEX_SECTOR)
        val headerKey = mifare.readBlock(INDEX_KEY_BLOCK) as ByteArray
        val cardId = getId(headerKey)
        val startSector = headerKey[SECTOR_OFFSET].toInt()

        val header = recoverHeader(startSector, stages, progress)

        // 5. calculate the offset in the header
        // If this is a debug card, clear all the previous punches
        if (cardId == DEBUG_CARD) {
            Arrays.fill(header, 0xff.toByte())
            header[0] = 0
        }
        var count = header[0].toInt() and 0xff
        val offsetInBlock = count % PUNCHES_PER_BLOCK

        //   a. check the station is different and not the start station.
        // allow punching the start station many times because the index is reset
        val prevStationId = if (count == 0) {
            -1
        } else {
            Punch.getStation(header, STATION_OFFSET + (count - 1) % PUNCHES_PER_BLOCK)
        }
        if (newPunch.station != START_STATION && prevStationId == newPunch.station) {
            progress(stages, stages)
            return
        }

        if (count == getMaxPunches(mifare)) {
            throw RuntimeException(context.getString(R.string.the_card_is_full))
        }

        val rewriteLastRecord = newPunch.station == START_STATION && prevStationId == newPunch.station
        if (rewriteLastRecord) {
            // Don't duplicate start punches
            --count
        } else {
            // 6. if the offset is 4, store the completed row to the proper block
            if (count != 0 && offsetInBlock == 0) {
                progress(6, stages)
                val block = getPunchBlock(count - PUNCHES_PER_BLOCK, startSector)
                authenticate(mifare.blockToSector(block))
                mifare.writeBlock(block, header)
                Arrays.fill(header, STATION_OFFSET, header.size, 0xff.toByte())
            }

            header[COUNT_OFFSET] = (count + 1).toByte()
        }

        // 7. add data to the header
        val blockOffset = count % PUNCHES_PER_BLOCK
        newPunch.serializeStation(header, STATION_OFFSET + blockOffset)
        if (blockOffset == 0) {
            // Store full timestamp for the first punch in the block
            newPunch.serializeTimestamp(header, TIME1_OFFSET)
        } else {
            // Store two-byte difference from the first punch timestamp in the block
            val timestamp0 = Punch.getTimestamp(header, TIME1_OFFSET)
            newPunch.serializeTimestamp(header, TIME2_OFFSET + (blockOffset - 1) * 2, timestamp0)
        }

        // 8. write header 2
        progress(7, stages)
        val headerBlock2 = startSector * 4 + HEADER_BLOCK2
        authenticate(startSector)
        mifare.writeBlock(headerBlock2, header)

        // 9. write header 1
        progress(8, stages)
        val headerBlock1 = startSector * 4 + HEADER_BLOCK1
        authenticate(startSector)
        mifare.writeBlock(headerBlock1, header)

        progress(stages, stages)
    }

    private fun getPunchBlock(index: Int, startSector: Int): Int {
        var sector = (index / PUNCHES_PER_SECTOR + startSector + 1)
        var sectorOffset = index % PUNCHES_PER_SECTOR / PUNCHES_PER_BLOCK
        if (sector >= mifare.sectorCount) {
            sector -= mifare.sectorCount
            // Block 0 isn't writable, shift everything down.
            if (++sectorOffset == 3) {
                sectorOffset = 0
                ++sector
            }
        }
        return sector * 4 + sectorOffset
    }

    data class Info(val cardNumber: Int, val punches: List<Punch>, val debugInfo: DebugInfo?)

    fun readOut(progress: Progress = Procedure.NO_PROGRESS): Info =
        readOut(1, progress).first()

    fun readOut(count: Int = 100, progress: Progress = Procedure.NO_PROGRESS): List<Info> {

        progress(0, 1)

        authenticate(INDEX_SECTOR)
        val indexHeader = mifare.readBlock(INDEX_KEY_BLOCK)!!
        val startSector = indexHeader[SECTOR_OFFSET].toInt() and 0xff

        val markedBlocks = BitSet()
        markedBlocks.set(INDEX_KEY_BLOCK)

        val result = ArrayList<Info>()

        var currentSector = startSector

        repeat(count) {
            val run = readOutRun(currentSector, markedBlocks, progress)

            if (result.isEmpty() || run.info.punches.isNotEmpty()) {
                result += run.info
            }

            val nextSector = run.nextSector

            if (nextSector <= 0 ||
                nextSector >= mifare.sectorCount ||
                nextSector == currentSector)
                return@repeat

            currentSector = nextSector
        }

        if (result.size == 1 && result[0].cardNumber == DEBUG_CARD) {
            val raw = readDebugInfo(((startSector + 1) % mifare.sectorCount) * 4)
            result[0] = result[0].copy(debugInfo = DebugInfo.parse(raw))
        }

        progress(1, 1)

        return result
    }

    private data class RunResult(
        val info: Info,
        val nextSector: Int
    )

    private fun readOutRun(startSector: Int, markedBlocks: BitSet, progress: Progress): RunResult {

        fun checkAndMark(block: Int): Boolean {
            if (markedBlocks[block]) {
                return false
            }
            markedBlocks.set(block)
            return true
        }

        progress(1, 10)

        authenticate(startSector)

        val headerBlock = startSector * 4 + INDEX_KEY_BLOCK
        if (!checkAndMark(headerBlock)) {
            return RunResult(Info(cardNumber = 0, punches = emptyList(), debugInfo = null), startSector)
        }

        val headerKey = mifare.readBlock(headerBlock)!!

        val cardId = getId(headerKey)
        val nextSector = headerKey[PREV_SECTOR_OFFSET].toInt() and 0xff

        if (!checkAndMark(startSector * 4 + HEADER_BLOCK1)
            || !checkAndMark(startSector * 4 + HEADER_BLOCK2)) {
            return RunResult(Info(cardNumber = 0, punches = emptyList(), debugInfo = null), startSector)
        }

        val header = recoverHeader(startSector, 8, progress)

        val count = header[COUNT_OFFSET].toInt() and 0xff

        val punches = ArrayList<Punch>(count)

        if (count > 0) {
            var tail = count % PUNCHES_PER_BLOCK
            if (tail == 0)
                tail = PUNCHES_PER_BLOCK

            val wholeBlocks = (count - tail) / PUNCHES_PER_BLOCK

            repeat(wholeBlocks) { i ->
                val block = getPunchBlock(i * PUNCHES_PER_BLOCK, startSector)
                progress(i, wholeBlocks)

                if (!checkAndMark(block)) {
                    return RunResult(Info(cardNumber = 0, punches = emptyList(), debugInfo = null), startSector)
                }

                authenticate(mifare.blockToSector(block))
                val data = mifare.readBlock(block)!!

                readPunchesFromBlock(PUNCHES_PER_BLOCK, data, punches)
            }

            readPunchesFromBlock(tail, header, punches)
        }

        return RunResult(
            Info(cardId, punches, null),
            nextSector
        )
    }

    private fun readPunchesFromBlock(count: Int, data: ByteArray, punches: ArrayList<Punch>) {
        var timestamp0: Long = 0
        for (offset in 0 until count) {
            val stationId = Punch.getStation(data, STATION_OFFSET + offset)
            val punch = if (offset == 0) {
                timestamp0 = Punch.getTimestamp(data, TIME1_OFFSET)
                Punch(stationId, timestamp0)
            } else {
                val timestamp = Punch.getTimestamp(data, TIME2_OFFSET + 2 * (offset - 1), timestamp0)
                Punch(stationId, timestamp)
            }
            punches.add(punch)
        }
    }

    private fun readDebugInfo(startBlock: Int): ByteArray {
        val buffer = java.io.ByteArrayOutputStream()
        var totalSize = -1   // unknown until the first block is read
        var block = startBlock

        while (totalSize < 0 || buffer.size() < totalSize) {

            val b = block % 64

            // skip block 0 and sector trailer
            if (b == 0 || b % 4 == 3) {
                block++
                continue
            }

            val sector = mifare.blockToSector(b)
            authenticate(sector)

            val data = mifare.readBlock(b) as ByteArray
            buffer.write(data, 0, data.size)

            // First block contains the 2-byte little-endian total size (prefix included)
            if (totalSize < 0 && buffer.size() >= 2) {
                val raw = buffer.toByteArray()
                totalSize = (raw[0].toInt() and 0xFF) or ((raw[1].toInt() and 0xFF) shl 8)
            }

            block++
        }

        // Trim any padding from the last block
        return buffer.toByteArray().copyOf(totalSize)
    }

}
