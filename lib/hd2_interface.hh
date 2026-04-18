#ifndef HD2INTERFACE_HH
#define HD2INTERFACE_HH

#include "usbserial.hh"
#include <functional>

class Codeplug;

/** Implements the serial communication interface to the Ailunce HD2 DMR radio.
 *
 * The HD2 uses a CH340 USB-serial chip at a non-standard 119200 baud rate with a custom
 * framing protocol. Two command families are used:
 *   - b1=0x0F: 128-byte "small setting" reads (header, VFO, settings regions)
 *   - b1=0x31: 1024-byte block reads/writes (channels, zones, rx groups, tables)
 *
 * Protocol reverse-engineered from USB pcaps of the official Windows CPS.
 *
 * @ingroup hd2 */
class HD2Interface : public USBSerial
{
  Q_OBJECT

public:
  /** Constructs an interface to the Ailunce HD2 from the specified USB descriptor. */
  HD2Interface(const USBDeviceDescriptor &descriptor,
               const ErrorStack &err=ErrorStack(), QObject *parent=nullptr);

  /** Returns radio identification info. */
  RadioInfo identifier(const ErrorStack &err);

  /** Reads the full codeplug from the device. */
  bool readCodeplug(Codeplug &codeplug, std::function<void(unsigned int, unsigned int)> progress,
                    const ErrorStack &err=ErrorStack());

  /** Writes the codeplug to the device. */
  bool writeCodeplug(const Codeplug &codeplug, std::function<void(unsigned int, unsigned int)> progress,
                     const ErrorStack &err=ErrorStack());

  /** Sends a WriteCommit frame (b1=0x0E) with the IARU band limits.
   * The 16-byte payload contains 8 BCD LE frequency values (× 100 kHz):
   * RX A lo/hi, TX A lo/hi, RX B lo/hi, TX B lo/hi. */
  bool writeBandLimits(const uint8_t *data16, const ErrorStack &err=ErrorStack());

  /** Sends END command to reboot the radio. */
  bool reboot(const ErrorStack &err=ErrorStack());

  /** Closes and reopens the serial port to allow the radio to reboot between
   *  read and write sessions. */
  bool reconnect(const ErrorStack &err=ErrorStack());

  // Stub implementations — HD2 uses readCodeplug/writeCodeplug instead.
  bool read_start(uint32_t bank, uint32_t addr, const ErrorStack &err=ErrorStack());
  bool read(uint32_t bank, uint32_t addr, uint8_t *data, int nbytes, const ErrorStack &err=ErrorStack());
  bool read_finish(const ErrorStack &err=ErrorStack());
  bool write_start(uint32_t bank, uint32_t addr, const ErrorStack &err=ErrorStack());
  bool write(uint32_t bank, uint32_t addr, uint8_t *data, int nbytes, const ErrorStack &err=ErrorStack());
  bool write_finish(const ErrorStack &err=ErrorStack());

public:
  /** Returns some information about this interface. */
  static USBDeviceInfo interfaceInfo();
  /** Tries to find all matching serial interfaces. */
  static QList<USBDeviceDescriptor> detect(bool saveOnly=true);

protected:
  /** Protocol families. */
  enum Family : uint8_t {
    SmallSetting = 0x0F,   ///< 128-byte reads for settings regions.
    LargeBlock   = 0x31    ///< 1024-byte block reads/writes.
  };

  /** Codeplug region descriptor. */
  struct Region {
    const char *name;
    uint16_t startAddr;
    uint16_t endAddr;
    uint16_t chunkSize;
    uint8_t  family;
  };

  /** The 8 codeplug regions, in read order. */
  static const Region _regions[];
  /** Number of codeplug regions. */
  static const unsigned int _numRegions;

  /** Computes the checksum for a read command frame. */
  static uint8_t checksum(uint16_t addr, uint16_t size, uint8_t family);

  /** Builds an 11-byte read command frame. */
  static QByteArray buildReadCommand(uint8_t family, uint16_t addr, uint16_t size, uint8_t percent=0);

  /** Builds a 4107-byte write command frame (4 blocks at once). */
  static QByteArray buildWriteCommand(uint16_t addr, const uint8_t *data, uint8_t percent=0);

  /** Sends a command and receives the full response with retry logic. */
  bool readChunk(uint8_t family, uint16_t addr, uint16_t size,
                 QByteArray &payload, uint8_t percent=0,
                 const ErrorStack &err=ErrorStack());

  /** Writes a 4-block (4096-byte) frame and waits for the ACK. */
  bool writeBlockChunk(uint16_t addr, const uint8_t *data, uint8_t percent=0,
                       const ErrorStack &err=ErrorStack());

  /** Writes a 128-byte small-setting frame and waits for the ACK. */
  bool writeSmallChunk(uint16_t addr, const uint8_t *data, uint8_t percent=0,
                       const ErrorStack &err=ErrorStack());

  /** Drains the radio's boot debug log. */
  void drainBootLog();

  /** Queries the radio firmware version. */
  bool getVersion(QString &version, const ErrorStack &err=ErrorStack());

protected:
  /** Holds the firmware version string, once identified. */
  QString _firmwareVersion;
};

#endif // HD2INTERFACE_HH
