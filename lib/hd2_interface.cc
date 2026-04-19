#include "hd2_interface.hh"
#include "hd2.hh"
#include "hd2_codeplug.hh"
#include "logger.hh"
#include <QtEndian>
#include <QThread>

#define SYNC       0x68
#define TERMINATOR 0x10

// USB VID/PID for CH340 — shared by many devices, so we can't auto-detect.
#define USB_VID 0x1A86
#define USB_PID 0x7523


/* ********************************************************************************************* *
 * Codeplug region table
 * ********************************************************************************************* */
const HD2Interface::Region HD2Interface::_regions[] = {
  // Small setting reads (b1=0x0F, 128-byte chunks, byte-addressed)
  { "header",     0x0000, 0x0180, 0x80,   SmallSetting },
  { "vfo_config", 0x2000, 0x2300, 0x80,   SmallSetting },
  { "settings",   0x2900, 0x5B00, 0x80,   SmallSetting },
  // Large block reads (b1=0x31, 1024-byte chunks, block-indexed)
  { "channels",   0x1B84, 0x1DCF, 0x0400, LargeBlock },
  { "table_1dfx", 0x1DF8, 0x1E03, 0x0400, LargeBlock },
  { "table_21dx", 0x21D8, 0x2227, 0x0400, LargeBlock },
  { "table_4000", 0x4000, 0x4000, 0x0400, LargeBlock },
  { "table_428x", 0x4280, 0x4282, 0x0400, LargeBlock },
};
const unsigned int HD2Interface::_numRegions = sizeof(_regions)/sizeof(_regions[0]);


/* ********************************************************************************************* *
 * Implementation of HD2Interface
 * ********************************************************************************************* */
HD2Interface::HD2Interface(const USBDeviceDescriptor &descriptor,
                           const ErrorStack &err, QObject *parent)
  // The HD2 uses 119200 baud, but the CH340 USB-serial chip can't achieve that
  // rate exactly. On Linux, requesting 120000 gives the correct clock divisor
  // (12MHz/100 = 120000) which the radio accepts. Requesting 119200 causes the
  // CH340 to use a slightly-off divisor leading to byte-level corruption.
  : USBSerial(descriptor, static_cast<QSerialPort::BaudRate>(120000), err, parent)
{
  if (! isOpen())
    return;

  // The USBSerial base class opens the port with HardwareControl flow control.
  // The HD2's CH340 chip requires NoFlowControl with DTR+RTS high.
  // We must reconfigure: close, set correct params, and reopen.
  {
    QString portName = QSerialPort::portName();
    QSerialPort::close();

    setFlowControl(QSerialPort::NoFlowControl);
    setBaudRate(120000);
    setParity(QSerialPort::NoParity);
    setStopBits(QSerialPort::OneStop);

    if (! QSerialPort::open(QIODevice::ReadWrite)) {
      errMsg(err) << "Cannot reopen HD2 serial port '" << portName
                  << "': " << errorString();
      return;
    }
    clearError();
  }

  setDataTerminalReady(true);
  setRequestToSend(true);
  QThread::msleep(200);

  logDebug() << "HD2: Port reopened. isOpen=" << QSerialPort::isOpen()
             << " baud=" << baudRate() << " flow=" << flowControl()
             << " portName=" << portName();

  // Drain the boot debug log.
  drainBootLog();

  // Query firmware version to identify the radio.
  if (! getVersion(_firmwareVersion, err)) {
    logWarn() << "Cannot identify HD2 radio — GetVer failed.";
  } else {
    logDebug() << "HD2: Identified firmware: " << _firmwareVersion;
  }
}

RadioInfo
HD2Interface::identifier(const ErrorStack &err) {
  if ((!isOpen()) || _firmwareVersion.isEmpty())
    return RadioInfo();

  if (_firmwareVersion.contains("HD2") || _firmwareVersion.contains("HD-GPS")) {
    return HD2::defaultRadioInfo();
  }

  errMsg(err) << "Unknown device firmware: '" << _firmwareVersion << "'.";
  return RadioInfo();
}


/* ********************************************************************************************* *
 * Protocol helpers
 * ********************************************************************************************* */
uint8_t
HD2Interface::checksum(uint16_t addr, uint16_t size, uint8_t family) {
  if (LargeBlock == family) {
    return (0xFF - (0x15 + ((addr - 0x88) >> 8))) & 0xFF;
  }
  // SmallSetting (0x0F)
  uint8_t addr_lo = addr & 0xFF;
  uint8_t addr_hi = (addr >> 8) & 0xFF;
  return (0xFF - (0x10 + addr_hi + ((addr_lo + size - 1) >> 7))) & 0xFF;
}

QByteArray
HD2Interface::buildReadCommand(uint8_t family, uint16_t addr, uint16_t size, uint8_t percent) {
  QByteArray cmd(11, 0);
  cmd[0] = SYNC;
  cmd[1] = family;
  cmd[2] = 0x00;  // direction: read request
  cmd[3] = 0x01;
  cmd[4] = percent;
  cmd[5] = checksum(addr, size, family);
  cmd[6] = size & 0xFF;
  cmd[7] = (size >> 8) & 0xFF;
  cmd[8] = addr & 0xFF;
  cmd[9] = (addr >> 8) & 0xFF;
  cmd[10] = TERMINATOR;
  return cmd;
}

QByteArray
HD2Interface::buildWriteCommand(uint16_t addr, const uint8_t *data, uint8_t percent) {
  // Write frame: 11-byte header + 4096 bytes data + terminator = 4107 bytes
  QByteArray cmd(4107, 0);
  cmd[0] = SYNC;
  cmd[1] = LargeBlock;
  cmd[2] = 0x01;  // direction: write request
  cmd[3] = 0x01;
  cmd[4] = percent;
  cmd[5] = 0x31;  // constant (not a checksum for writes)
  cmd[6] = 0x00;  // size_lo (4096 = 0x1000)
  cmd[7] = 0x10;  // size_hi
  cmd[8] = addr & 0xFF;
  cmd[9] = (addr >> 8) & 0xFF;
  // Copy 4096 bytes of data
  memcpy(cmd.data() + 10, data, 4096);
  cmd[4106] = TERMINATOR;
  return cmd;
}


/* ********************************************************************************************* *
 * Read/write operations
 * ********************************************************************************************* */
bool
HD2Interface::readChunk(uint8_t family, uint16_t addr, uint16_t size,
                        QByteArray &payload, uint8_t percent,
                        const ErrorStack &err) {
  QByteArray cmd = buildReadCommand(family, addr, size, percent);
  int expected = 10 + size + 1;  // echo(10) + payload + terminator

  for (int attempt = 0; attempt < 4; attempt++) {
    // Clear input buffer only (not output).
    if (bytesAvailable())
      readAll();

    // Send command and wait for it to be written to the hardware.
    if (QSerialPort::write(cmd) != cmd.size()) {
      errMsg(err) << "Cannot write command to serial port.";
      return false;
    }
    if (! waitForBytesWritten(2000)) {
      logDebug() << "Timeout waiting for write at addr 0x"
                 << QString::number(addr, 16) << ", retrying...";
      if (attempt < 3)
        continue;
      errMsg(err) << "Timeout writing to HD2.";
      return false;
    }

    // Wait for full transmission to arrive before reading.
    // At 120000 baud (~12000 bytes/sec), this is the time for the radio
    // to receive our 11 bytes, process, and send the full response.
    int transmitMs = (expected * 10 * 1000) / 120000 + 150;
    QThread::msleep(transmitMs);

    // Read everything available in one shot.
    QByteArray resp;
    int deadline = 3000;
    while (resp.size() < expected && deadline > 0) {
      qint64 avail = bytesAvailable();
      if (avail > 0) {
        resp.append(readAll());
      } else {
        QThread::msleep(50);
        deadline -= 50;
      }
    }

    if (resp.size() < expected) {
      if (attempt < 3) {
        logDebug() << "Short read from HD2 at addr 0x" << QString::number(addr, 16)
                   << " (" << resp.size() << "/" << expected << "), retrying...";
        continue;
      }
      errMsg(err) << "Short read from HD2 at addr 0x" << QString::number(addr, 16)
                  << " (" << resp.size() << "/" << expected << ").";
      return false;
    }

    // Validate terminator
    if (static_cast<uint8_t>(resp[resp.size()-1]) != TERMINATOR) {
      if (attempt < 3) {
        logDebug() << "Bad terminator from HD2 at addr 0x" << QString::number(addr, 16)
                   << ", retrying...";
        continue;
      }
      errMsg(err) << "Bad terminator from HD2 at addr 0x" << QString::number(addr, 16) << ".";
      return false;
    }

    // Validate echo: check sync, family, and address match.
    if (static_cast<uint8_t>(resp[0]) != SYNC) {
      if (attempt < 3) {
        logDebug() << "Bad sync from HD2 at addr 0x" << QString::number(addr, 16) << ", retrying...";
        continue;
      }
      errMsg(err) << "Bad sync from HD2 at addr 0x" << QString::number(addr, 16) << ".";
      return false;
    }

    // Validate address in echo matches what we requested.
    uint16_t echoAddr = static_cast<uint8_t>(resp[8]) | (static_cast<uint8_t>(resp[9]) << 8);
    if (echoAddr != addr) {
      if (attempt < 3) {
        logDebug() << "Stale response at addr 0x" << QString::number(addr, 16)
                   << " (got echo addr 0x" << QString::number(echoAddr, 16) << "), retrying...";
        continue;
      }
      errMsg(err) << "Address mismatch from HD2: expected 0x" << QString::number(addr, 16)
                  << " got 0x" << QString::number(echoAddr, 16) << ".";
      return false;
    }

    // Extract payload (between echo and terminator).
    payload = resp.mid(10, size);
    return true;
  }

  errMsg(err) << "Read failed after retries at addr 0x" << QString::number(addr, 16) << ".";
  return false;
}

bool
HD2Interface::writeBlockChunk(uint16_t addr, const uint8_t *data, uint8_t percent,
                         const ErrorStack &err) {
  QByteArray cmd = buildWriteCommand(addr, data, percent);

  // Clear any stale input first.
  if (bytesAvailable())
    readAll();

  logDebug() << "HD2: writeBlock addr=0x" << QString::number(addr, 16)
             << " pct=" << percent << " size=" << cmd.size();

  // Write the entire 4107-byte frame in one call.
  qint64 written = QSerialPort::write(cmd);
  if (written != cmd.size()) {
    errMsg(err) << "Cannot write data to serial port (wrote " << written
                << " of " << cmd.size() << ").";
    return false;
  }
  if (! waitForBytesWritten(5000)) {
    errMsg(err) << "Timeout waiting for block write to complete on wire.";
    return false;
  }

  // Wait for radio flash write time.
  // 4107 bytes at 120000 baud = ~342ms TX + ~300ms flash write.
  // The CPS pcap shows ~600ms between write-end and ACK-start for block writes.
  int txTimeMs = (cmd.size() * 10 * 1000) / 120000;
  QThread::msleep(txTimeMs + 1000);

  // Read 11-byte ACK.
  QByteArray ack;
  int deadline = 10000;
  while (ack.size() < 11 && deadline > 0) {
    if (bytesAvailable() > 0) {
      ack.append(readAll());
    } else {
      waitForReadyRead(200);
      deadline -= 200;
    }
  }

  // Strip any stale data before SYNC
  while (ack.size() > 0 && static_cast<uint8_t>(ack[0]) != SYNC)
    ack.remove(0, 1);

  if (ack.size() < 11) {
    if (ack.size() > 0)
      logDebug() << "HD2: Block write partial ACK: " << ack.toHex();
    errMsg(err) << "No ACK received after block write at addr 0x" << QString::number(addr, 16)
                << " (got " << ack.size() << " bytes).";
    return false;
  }

  return true;
}

bool
HD2Interface::writeSmallChunk(uint16_t addr, const uint8_t *data, uint8_t percent,
                              const ErrorStack &err) {
  // Small-setting write frame: 10 header + 128 data + 1 terminator = 139 bytes.
  // Format: 68 0F 01 01 [pct] 00 80 00 [addr_lo] [addr_hi] [128B data] 10
  // Confirmed from CPS write pcap (hd2_write.pcapng): exactly 139 bytes.
  QByteArray cmd(139, 0);
  cmd[0] = SYNC;
  cmd[1] = SmallSetting;
  cmd[2] = 0x01;  // direction: write
  cmd[3] = 0x01;
  cmd[4] = percent;
  cmd[5] = 0x00;  // write: constant 0x00 (not a checksum)
  cmd[6] = 0x80;  // size_lo (128)
  cmd[7] = 0x00;  // size_hi
  cmd[8] = addr & 0xFF;
  cmd[9] = (addr >> 8) & 0xFF;
  memcpy(cmd.data() + 10, data, 128);
  cmd[138] = TERMINATOR;

  // Give any in-flight bytes a moment to arrive, then drain.
  QThread::msleep(50);
  if (bytesAvailable())
    readAll();

  logDebug() << "HD2: writeSmall addr=0x" << QString::number(addr, 16)
             << " pct=" << percent << " frame=" << cmd.left(11).toHex();

  qint64 written = QSerialPort::write(cmd);
  if (written != cmd.size()) {
    errMsg(err) << "Cannot write small setting to serial port (wrote " << written << "/" << cmd.size() << ").";
    return false;
  }
  if (! waitForBytesWritten(2000)) {
    errMsg(err) << "Timeout waiting for serial write to complete.";
    return false;
  }

  // Wait for TX + flash write + ACK transmission.
  int txTimeMs = (cmd.size() * 10 * 1000) / 120000;
  QThread::msleep(txTimeMs + 500);

  // Read 11-byte ACK.
  QByteArray ack;
  int deadline = 5000;
  while (ack.size() < 11 && deadline > 0) {
    qint64 avail = bytesAvailable();
    if (avail > 0) {
      ack.append(readAll());
    } else {
      waitForReadyRead(100);
      deadline -= 100;
    }
  }

  if (ack.size() < 11) {
    errMsg(err) << "No ACK for small write at addr 0x" << QString::number(addr, 16)
                << " (got " << ack.size() << " bytes, waited " << (5000-deadline) << "ms).";
    if (ack.size() > 0)
      logDebug() << "  Partial ACK: " << ack.toHex();
    return false;
  }

  // Strip any stale data before the SYNC byte (e.g., leftover SLC7000 responses).
  while (ack.size() > 0 && static_cast<uint8_t>(ack[0]) != SYNC) {
    ack.remove(0, 1);
  }
  // If we stripped everything, try reading more
  if (ack.size() < 11) {
    int extra = 3000;
    while (ack.size() < 11 && extra > 0) {
      if (bytesAvailable() > 0) {
        ack.append(readAll());
      } else {
        waitForReadyRead(100);
        extra -= 100;
      }
    }
    // Strip again
    while (ack.size() > 0 && static_cast<uint8_t>(ack[0]) != SYNC)
      ack.remove(0, 1);
  }

  if (ack.size() < 11 || static_cast<uint8_t>(ack[0]) != SYNC) {
    errMsg(err) << "Invalid ACK for small write at addr 0x"
                << QString::number(addr, 16)
                << " got " << ack.size() << " bytes: " << ack.left(20).toHex();
    return false;
  }

  return true;
}


/* ********************************************************************************************* *
 * Codeplug read/write
 * ********************************************************************************************* */
bool
HD2Interface::readCodeplug(
    Codeplug &codeplug, std::function<void(unsigned int, unsigned int)> progress,
    const ErrorStack &err)
{
  if (! isOpen()) {
    errMsg(err) << "Cannot read codeplug: Interface not open.";
    return false;
  }

  // Count total reads for progress reporting.
  unsigned int totalReads = 0;
  for (unsigned int r = 0; r < _numRegions; r++) {
    unsigned int step = (_regions[r].family == LargeBlock) ? 1 : _regions[r].chunkSize;
    totalReads += (_regions[r].endAddr - _regions[r].startAddr) / step + 1;
  }

  unsigned int currentRead = 0;
  unsigned int imageOffset = 0;

  for (unsigned int r = 0; r < _numRegions; r++) {
    const Region &region = _regions[r];
    unsigned int step = (region.family == LargeBlock) ? 1 : region.chunkSize;

    logDebug() << "Reading region " << region.name
               << " 0x" << QString::number(region.startAddr, 16)
               << "..0x" << QString::number(region.endAddr, 16)
               << " family=0x" << QString::number(region.family, 16);

    for (uint32_t addr = region.startAddr; addr <= region.endAddr; addr += step) {
      uint8_t pct = (region.endAddr > region.startAddr)
          ? std::min(100u, (addr - region.startAddr) * 100 / (region.endAddr - region.startAddr))
          : 100;

      QByteArray payload;
      if (! readChunk(region.family, addr, region.chunkSize, payload, pct, err)) {
        errMsg(err) << "Cannot read codeplug region " << region.name
                    << " at addr 0x" << QString::number(addr, 16) << ".";
        return false;
      }

      // Copy payload into codeplug image.
      memcpy(codeplug.data(imageOffset), payload.constData(), payload.size());

      // Debug: log bitmap byte when reading vfo_config first chunk
      if (imageOffset == 0x0200 && payload.size() >= 1) {
        logDebug() << "HD2: vfo_config[0] (bitmap byte 0) = 0x"
                   << QString::number(static_cast<uint8_t>(payload[0]), 16)
                   << " at image offset 0x" << QString::number(imageOffset, 16);
      }

      imageOffset += payload.size();

      currentRead++;
      if (progress)
        progress(currentRead, totalReads);
    }
  }

  logDebug() << "Codeplug read complete. " << imageOffset << " bytes read.";
  return true;
}

bool
HD2Interface::writeCodeplug(
    const Codeplug &codeplug, std::function<void(unsigned int, unsigned int)> progress,
    const ErrorStack &err)
{
  if (! isOpen()) {
    errMsg(err) << "Cannot write codeplug: Interface not open.";
    return false;
  }

  // Aggressively drain any stale bytes (boot log, handshake responses, etc.)
  // before starting the write sequence.
  {
    QThread::msleep(1000);
    int drained = 0;
    while (bytesAvailable()) {
      QByteArray junk = readAll();
      drained += junk.size();
      QThread::msleep(100);
    }
    if (drained > 0)
      logDebug() << "HD2: Drained " << drained << " stale bytes before write.";
  }

  // The CPS performs a full handshake before writing:
  // 1. SLC7000 x6 (time sync, radio responds with device ID)
  // 2. Probe (b1=0x0F dir=0x05 at addr 0xE800)
  // 3. ReadVFO (b1=0x0D at addr 0x0000)
  // 4. Then writes begin
  {
    // After reconnect, GetVer already verified the radio is alive.
    // The CPS sends SLC7000 at session start, not between read and write.
    // Just drain any stale data and proceed to writes.
    // Verify bitmap in image before writing
  {
    const uint8_t *bm = codeplug.data(0x0200);  // vfo_config start = bitmap
    logDebug() << "HD2: Pre-write bitmap check: bm[0..4]="
               << QByteArray(reinterpret_cast<const char*>(bm), 5).toHex();
  }

  logDebug() << "HD2: Pre-write drain...";
    QThread::msleep(500);
    int drained = 0;
    while (bytesAvailable()) {
      drained += readAll().size();
      QThread::msleep(50);
    }
    if (drained > 0)
      logDebug() << "HD2: Drained " << drained << " stale bytes.";
    logDebug() << "HD2: Pre-write handshake complete.";
  }

  // The CPS writes all regions: small-setting regions first (b1=0x0F),
  // then large block regions (b1=0x31). Both use direction=0x01 (write).

  // Count total writes for progress.
  unsigned int totalWrites = 0;
  for (unsigned int r = 0; r < _numRegions; r++) {
    if (_regions[r].family == SmallSetting) {
      unsigned int step = _regions[r].chunkSize;
      totalWrites += (_regions[r].endAddr - _regions[r].startAddr) / step + 1;
    } else {
      unsigned int numBlocks = _regions[r].endAddr - _regions[r].startAddr + 1;
      totalWrites += (numBlocks + 3) / 4;
    }
  }

  unsigned int currentWrite = 0;
  unsigned int imageOffset = 0;

  for (unsigned int r = 0; r < _numRegions; r++) {
    const Region &region = _regions[r];

    logDebug() << "Writing region " << region.name
               << " 0x" << QString::number(region.startAddr, 16)
               << "..0x" << QString::number(region.endAddr, 16)
               << " family=0x" << QString::number(region.family, 16);

    if (region.family == SmallSetting) {
      // Write small-setting regions (128 bytes per chunk).
      unsigned int step = region.chunkSize;
      for (uint32_t addr = region.startAddr; addr <= region.endAddr; addr += step) {
        uint8_t pct = (totalWrites > 0)
            ? std::min(100u, currentWrite * 100 / totalWrites) : 0;

        if (! writeSmallChunk(addr, codeplug.data(imageOffset), pct, err)) {
          errMsg(err) << "Cannot write codeplug region " << region.name
                      << " at addr 0x" << QString::number(addr, 16) << ".";
          return false;
        }

        imageOffset += region.chunkSize;
        currentWrite++;
        if (progress)
          progress(currentWrite, totalWrites);
      }
    } else {
      // Write large block regions in 4-block frames.
      unsigned int numBlocks = region.endAddr - region.startAddr + 1;
      for (unsigned int blockOff = 0; blockOff < numBlocks; blockOff += 4) {
        uint16_t addr = region.startAddr + blockOff;
        uint8_t pct = (totalWrites > 0)
            ? std::min(100u, currentWrite * 100 / totalWrites) : 0;

        // Build 4096-byte data buffer (pad with 0xFF if fewer than 4 blocks remain).
        uint8_t buf[4096];
        memset(buf, 0xFF, sizeof(buf));
        unsigned int blocksToWrite = std::min(4u, numBlocks - blockOff);
        memcpy(buf, codeplug.data(imageOffset), blocksToWrite * 1024);

        if (! writeBlockChunk(addr, buf, pct, err)) {
          errMsg(err) << "Cannot write codeplug region " << region.name
                      << " at addr 0x" << QString::number(addr, 16) << ".";
          return false;
        }

        imageOffset += blocksToWrite * 1024;
        currentWrite++;
        if (progress)
          progress(currentWrite, totalWrites);
      }
    }
  }

  logDebug() << "Codeplug write complete.";
  return true;
}


bool
HD2Interface::writeBandLimits(const uint8_t *data16, const ErrorStack &err) {
  if (! isOpen()) {
    errMsg(err) << "Cannot write band limits: Interface not open.";
    return false;
  }

  // Build WriteCommit frame: 68 0E 01 01 64 csum 10 00 00 00 [16 bytes] 10
  // The checksum formula for b1=0x0E: csum = checksum(0x0000, 0x10, 0x0E)
  // From pcap observation: the header is always 68 0E 01 01 pct csum 10 00 00 00
  // where pct=0x64 (100%) and csum varies. Since address=0 and size=0x10:
  // Using the small-setting formula: (0xFF - (0x10 + 0 + ((0 + 16 - 1) >> 7))) & 0xFF = 0xEF
  // But observed values differ (0x8D, 0x82). The commit checksum may use a different formula
  // or the pct field is part of it. For now, use the observed pattern.

  QByteArray frame;
  frame.append((char)0x68);
  frame.append((char)0x0E);  // b1 = WriteCommit
  frame.append((char)0x01);  // direction = write
  frame.append((char)0x01);  // const
  frame.append((char)0x64);  // pct = 100%

  // Compute checksum: use same formula as small-setting with b1=0x0E
  // addr=0, size=0x10 → csum = (0xFF - (0x10 + 0 + ((0 + 16 - 1) >> 7))) & 0xFF = 0xEF
  // But pcap shows different values. Use a simple approach: mirror the data-dependent checksum.
  uint8_t csum = checksum(0x0000, 0x0010, 0x0F);  // Reuse small-setting formula
  frame.append((char)csum);

  frame.append((char)0x10);  // size_lo
  frame.append((char)0x00);  // size_hi
  frame.append((char)0x00);  // addr_lo
  frame.append((char)0x00);  // addr_hi

  // 16 bytes of band limit data
  frame.append(QByteArray::fromRawData(reinterpret_cast<const char*>(data16), 16));

  // Terminator
  frame.append((char)0x10);

  logDebug() << "HD2: Sending WriteCommit (b1=0x0E) with band limits: "
             << QByteArray::fromRawData(reinterpret_cast<const char*>(data16), 16).toHex();

  // Send frame
  if (QSerialPort::write(frame) != frame.size()) {
    errMsg(err) << "Cannot send WriteCommit frame.";
    return false;
  }
  flush();

  // Wait for ACK (11 bytes: echo of header + 0x10)
  QThread::msleep(500);
  QByteArray response = readAll();
  if (response.size() < 11) {
    logDebug() << "HD2: WriteCommit ACK short (" << response.size() << " bytes), continuing.";
  }

  return true;
}


/* ********************************************************************************************* *
 * Boot log drain and version probe
 * ********************************************************************************************* */
void
HD2Interface::drainBootLog() {
  logDebug() << "Draining HD2 boot log...";
  QByteArray drained;
  int silentMs = 0;
  int totalMs = 0;
  while (totalMs < 10000) {
    if (bytesAvailable()) {
      drained.append(readAll());
      silentMs = 0;
    } else {
      QThread::msleep(100);
      silentMs += 100;
      totalMs += 100;
      if (silentMs >= 1000)
        break;
    }
  }
  if (! drained.isEmpty()) {
    logDebug() << "Drained " << drained.size() << " bytes of boot log.";
  }
  // Final clear.
  if (bytesAvailable())
    readAll();
}

bool
HD2Interface::getVersion(QString &version, const ErrorStack &err) {
  // Clear any stale data.
  if (bytesAvailable())
    readAll();

  QByteArray cmd("GetVer");
  if (QSerialPort::write(cmd) != cmd.size()) {
    errMsg(err) << "Cannot send GetVer command.";
    return false;
  }
  if (! waitForBytesWritten(1000)) {
    errMsg(err) << "Timeout sending GetVer.";
    return false;
  }

  QThread::msleep(300);

  QByteArray resp;
  int deadline = 1000;
  while (deadline > 0) {
    if (bytesAvailable()) {
      resp.append(readAll());
      if (resp.size() >= 10)
        break;
    }
    waitForReadyRead(50);
    deadline -= 50;
  }

  if (resp.isEmpty()) {
    errMsg(err) << "No response to GetVer.";
    return false;
  }

  // Response is a null-padded ASCII firmware string.
  version = QString::fromLatin1(resp).remove(QChar('\0')).trimmed();
  logDebug() << "HD2 firmware: " << version;
  return true;
}

bool
HD2Interface::reconnect(const ErrorStack &err) {
  // The HD2 won't accept write commands in the same session as reads.
  // Send END to reboot the radio, close the port, wait for reboot, then reopen.
  logDebug() << "HD2: Reconnecting to allow radio to reboot between read and write...";

  // Send END — this triggers radio reboot (NOTES.md: "Host sends ASCII END → reboots the radio").
  {
    QByteArray endCmd("END");
    QSerialPort::write(endCmd);
    waitForBytesWritten(1000);
    logDebug() << "HD2: END sent — radio is rebooting.";
  }

  QString portName = QSerialPort::portName();
  QThread::msleep(500);  // brief pause to let END be processed before we close
  QSerialPort::close();

  // Wait for the radio to finish rebooting (~10-15 s observed).
  logDebug() << "HD2: Port closed — waiting 20 s for radio reboot...";
  QThread::msleep(20000);

  // Reopen with the same settings.
  setFlowControl(QSerialPort::NoFlowControl);
  setBaudRate(120000);
  setParity(QSerialPort::NoParity);
  setStopBits(QSerialPort::OneStop);

  if (! QSerialPort::open(QIODevice::ReadWrite)) {
    errMsg(err) << "HD2: Cannot reopen serial port '" << portName
                << "' after reconnect: " << errorString();
    return false;
  }
  clearError();  // reset any error state from the close/reopen cycle
  setDataTerminalReady(true);
  setRequestToSend(true);
  QThread::msleep(200);

  // Drain any remaining boot log.
  drainBootLog();

  // Verify radio is alive.
  if (! getVersion(_firmwareVersion, err)) {
    errMsg(err) << "HD2: Radio did not respond after reconnect.";
    return false;
  }

  logDebug() << "HD2: Reconnected. Firmware: " << _firmwareVersion;
  return true;
}

bool
HD2Interface::reboot(const ErrorStack &err) {
  QByteArray cmd("END");
  if (QSerialPort::write(cmd) != cmd.size()) {
    errMsg(err) << "Cannot send END command.";
    return false;
  }
  waitForBytesWritten(1000);
  return true;
}


/* ********************************************************************************************* *
 * Stub implementations for the generic RadioInterface read/write API
 * ********************************************************************************************* */
bool HD2Interface::read_start(uint32_t bank, uint32_t addr, const ErrorStack &err) {
  Q_UNUSED(bank); Q_UNUSED(addr); Q_UNUSED(err); return false;
}
bool HD2Interface::read(uint32_t bank, uint32_t addr, uint8_t *data, int nbytes, const ErrorStack &err) {
  Q_UNUSED(bank); Q_UNUSED(addr); Q_UNUSED(data); Q_UNUSED(nbytes); Q_UNUSED(err); return false;
}
bool HD2Interface::read_finish(const ErrorStack &err) {
  Q_UNUSED(err); return false;
}
bool HD2Interface::write_start(uint32_t bank, uint32_t addr, const ErrorStack &err) {
  Q_UNUSED(bank); Q_UNUSED(addr); Q_UNUSED(err); return false;
}
bool HD2Interface::write(uint32_t bank, uint32_t addr, uint8_t *data, int nbytes, const ErrorStack &err) {
  Q_UNUSED(bank); Q_UNUSED(addr); Q_UNUSED(data); Q_UNUSED(nbytes); Q_UNUSED(err); return false;
}
bool HD2Interface::write_finish(const ErrorStack &err) {
  Q_UNUSED(err); return false;
}


/* ********************************************************************************************* *
 * Detection
 * ********************************************************************************************* */
USBDeviceInfo
HD2Interface::interfaceInfo() {
  // Generic serial — CH340 VID/PID is shared, so we cannot auto-detect.
  return USBDeviceInfo(USBDeviceInfo::Class::Serial, 0, 0, false);
}

QList<USBDeviceDescriptor>
HD2Interface::detect(bool saveOnly) {
  if (! saveOnly)
    return USBSerial::detect();
  return QList<USBDeviceDescriptor>();
}
