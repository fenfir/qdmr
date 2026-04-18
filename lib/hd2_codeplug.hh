#ifndef HD2CODEPLUG_HH
#define HD2CODEPLUG_HH

#include "codeplug.hh"
#include "channel.hh"
#include "contact.hh"

class Zone;
class RXGroupList;


/** Implements the binary codeplug for the Ailunce HD2 DMR radio.
 *
 * The codeplug is 714,752 (0xAE800) bytes organized into 8 regions read in order:
 *
 * <table>
 *  <tr><th>Image Offset</th> <th>Size</th>    <th>Region</th>         <th>Content</th></tr>
 *  <tr><td>0x000000</td>     <td>0x00200</td> <td>header</td>        <td>DMR IDs (2 x uint32 LE)</td></tr>
 *  <tr><td>0x000200</td>     <td>0x00380</td> <td>vfo_config</td>    <td>VFO-A/B settings</td></tr>
 *  <tr><td>0x000580</td>     <td>0x03280</td> <td>settings</td>      <td>Settings, contacts, group lists, radio IDs</td></tr>
 *  <tr><td>0x003800</td>     <td>0x93000</td> <td>channels</td>      <td>Priority contacts + channels (5/block x 176B)</td></tr>
 *  <tr><td>0x096800</td>     <td>0x03000</td> <td>zones</td>         <td>Zone definitions</td></tr>
 *  <tr><td>0x099800</td>     <td>0x14000</td> <td>rx_group_alias</td><td>RX Group Aliases (142B records)</td></tr>
 *  <tr><td>0x0AD800</td>     <td>0x00400</td> <td>table_4000</td>    <td>Single block</td></tr>
 *  <tr><td>0x0ADC00</td>     <td>0x00C00</td> <td>table_428x</td>    <td>Small table</td></tr>
 * </table>
 *
 * @ingroup hd2 */
class HD2Codeplug : public Codeplug
{
  Q_OBJECT

public:
  /** Implements the binary encoding of a single channel (176 bytes).
   * 5 channels per 1024-byte block, starting at block offset 0x80.
   * @ingroup hd2 */
  class ChannelElement : public Element
  {
  public:
    /** Channel mode flag values. */
    enum class Mode : uint32_t {
      DMR = 0x00000000,
      FM  = 0x00002000
    };

    /** Busy lock / admit criterion values at +0x2B bits 7:6. */
    enum class BusyLock : uint8_t {
      Forbid      = 0x00,
      Impolite    = 0x01,
      PoliteToCC  = 0x02,
      PoliteToAll = 0x03
    };

    /** Power level encoding across +0x21 and +0x29. */
    enum class Power : uint8_t {
      Low      = 0,
      Medium   = 1,
      High     = 2,
      ExtraLow = 3
    };

    /** PTT ID mode at +0x11 bits 1:0. Analog channels only. */
    enum class PttId : uint8_t {
      None = 0x00,
      BOT  = 0x01,
      EOT  = 0x02,
      Both = 0x03
    };

    /** TX Authority (analog) at +0x29 bits 5:4. */
    enum class TxAuthAnalog : uint8_t {
      AllowTX     = 0x00,
      ChannelFree = 0x01,
      ProhibitTX  = 0x03
    };

  protected:
    ChannelElement(uint8_t *ptr, size_t size);

  public:
    ChannelElement(uint8_t *ptr);

    bool isValid() const;
    void clear();

    static constexpr unsigned int size() { return 176; }

    /** Returns true if this is an FM channel. */
    virtual bool isFM() const;
    /** Returns true if this is a DMR channel. */
    virtual bool isDMR() const;

    /** Returns the channel name. */
    virtual QString name() const;
    /** Sets the channel name. */
    virtual void setName(const QString &name);

    /** Returns the RX frequency in Hz. */
    virtual Frequency rxFrequency() const;
    /** Sets the RX frequency. */
    virtual void setRXFrequency(Frequency freq);
    /** Returns the TX frequency in Hz. */
    virtual Frequency txFrequency() const;
    /** Sets the TX frequency. */
    virtual void setTXFrequency(Frequency freq);

    /** Returns the transmit contact DMR ID. */
    virtual uint32_t contactDmrId() const;
    /** Sets the transmit contact DMR ID. */
    virtual void setContactDmrId(uint32_t id);

    /** Returns the channel power. */
    virtual Channel::Power power() const;
    /** Sets the channel power. */
    virtual void setPower(Channel::Power pwr);

    /** Returns the color code (0-15). DMR only. */
    virtual unsigned int colorCode() const;
    /** Sets the color code. */
    virtual void setColorCode(unsigned int cc);
    /** Returns the time slot. DMR only. */
    virtual DMRChannel::TimeSlot timeSlot() const;
    /** Sets the time slot. */
    virtual void setTimeSlot(DMRChannel::TimeSlot ts);

    /** Returns the bandwidth (FM only). */
    virtual FMChannel::Bandwidth bandwidth() const;
    /** Sets the bandwidth. */
    virtual void setBandwidth(FMChannel::Bandwidth bw);

    /** Returns the RX CTCSS/DCS tone. */
    virtual SelectiveCall rxTone() const;
    /** Sets the RX tone. */
    virtual void setRXTone(const SelectiveCall &tone);
    /** Returns the TX CTCSS/DCS tone. */
    virtual SelectiveCall txTone() const;
    /** Sets the TX tone. */
    virtual void setTXTone(const SelectiveCall &tone);

    /** Returns the busy lock / admit criterion.
     * For digital channels this is also TX Authority: 00=Prohibit TX, 01=Always,
     * 10=Color Code, 11=Channel Free. */
    virtual BusyLock busyLock() const;
    /** Sets the busy lock. */
    virtual void setBusyLock(BusyLock bl);

    // ── HD2-specific per-channel fields ──

    /** Returns true if Channel Work Alone is enabled (+0x20 bit 6). */
    virtual bool workAlone() const;
    /** Sets Channel Work Alone. */
    virtual void setWorkAlone(bool on);

    /** Returns true if Default to Talkaround is enabled (+0x21 bit 1). */
    virtual bool talkaround() const;
    /** Sets Default to Talkaround. */
    virtual void setTalkaround(bool on);

    /** Returns true if Relay is enabled (+0x21 bit 7). */
    virtual bool relay() const;
    /** Sets Relay. */
    virtual void setRelay(bool on);

    /** Returns true if Scan Add is enabled (+0x21 bit 0). */
    virtual bool scanAdd() const;
    /** Sets Scan Add. */
    virtual void setScanAdd(bool on);

    /** Returns true if Fixed Key Decryption is enabled (+0x11 bit 5). */
    virtual bool fixedKeyDecrypt() const;
    /** Sets Fixed Key Decryption. */
    virtual void setFixedKeyDecrypt(bool on);

    /** Returns the PTT ID mode (+0x11 bits 1:0). Analog only. */
    virtual PttId pttId() const;
    /** Sets the PTT ID mode. */
    virtual void setPttId(PttId mode);

    /** Returns the Kill Code contact index (+0x2C, 1-based, 0=none). */
    virtual uint8_t killCode() const;
    /** Sets the Kill Code contact index. */
    virtual void setKillCode(uint8_t index);

    /** Returns the WakeUp Code contact index (+0x2E, 1-based, 0=none). */
    virtual uint8_t wakeUpCode() const;
    /** Sets the WakeUp Code contact index. */
    virtual void setWakeUpCode(uint8_t index);

    /** Returns the TX Authority for analog channels (+0x29 bits 5:4). */
    virtual TxAuthAnalog txAuthorityAnalog() const;
    /** Sets the TX Authority for analog channels. */
    virtual void setTxAuthorityAnalog(TxAuthAnalog auth);

    /** Returns the GPS Timing Report interval in seconds (+0x22).
     * 0 = OFF, 30-1000 in steps of 10. Encoding: (seconds-20)/10. */
    virtual unsigned int gpsTimingReport() const;
    /** Sets the GPS Timing Report interval. */
    virtual void setGpsTimingReport(unsigned int seconds);

    /** Returns the DTMF code index (+0x10 low 7 bits, 0-based). */
    virtual uint8_t dtmfCodeIndex() const;
    /** Sets the DTMF code index. */
    virtual void setDtmfCodeIndex(uint8_t index);

    /** Returns the number of inline RX list entries (DMR IDs at +0x30). */
    virtual unsigned int rxListCount() const;
    /** Returns the DMR ID at the given RX list index. */
    virtual uint32_t rxListEntry(unsigned int index) const;
    /** Clears the inline RX list. */
    virtual void clearRxList();
    /** Appends a DMR ID to the inline RX list. */
    virtual bool appendRxListEntry(uint32_t dmrId);

    /** Constructs a Channel object from this element. */
    virtual Channel *toChannelObj(Context &ctx, const ErrorStack &err=ErrorStack()) const;
    /** Links cross-references in a decoded Channel object. */
    virtual bool linkChannelObj(Channel *channel, Context &ctx, const ErrorStack &err=ErrorStack()) const;
    /** Encodes a Channel object into this element. */
    virtual bool encode(Channel *channel, Context &ctx, const ErrorStack &err=ErrorStack());

  protected:
    struct Offset : Element::Offset {
      /// @cond DO_NOT_DOCUMENT
      static constexpr unsigned int marker()       { return 0x00; }
      static constexpr unsigned int channelName()  { return 0x04; }
      static constexpr unsigned int modeFlags()    { return 0x10; }
      static constexpr unsigned int rxFreq()       { return 0x14; }
      static constexpr unsigned int txFreq()       { return 0x18; }
      static constexpr unsigned int contact()      { return 0x1C; }
      static constexpr unsigned int flagByte20()   { return 0x20; }
      static constexpr unsigned int powerByte1()   { return 0x21; }
      static constexpr unsigned int rxToneLo()     { return 0x24; }
      static constexpr unsigned int rxToneHi()     { return 0x25; }
      static constexpr unsigned int txToneLo()     { return 0x26; }
      static constexpr unsigned int txToneHi()     { return 0x27; }
      static constexpr unsigned int flagByte11()   { return 0x11; }
      static constexpr unsigned int gpsContact()   { return 0x12; }
      static constexpr unsigned int gpsTimingRpt() { return 0x22; }
      static constexpr unsigned int encryptFlags() { return 0x28; }
      static constexpr unsigned int flagByte29()   { return 0x29; }
      static constexpr unsigned int ccTsMode()     { return 0x2A; }
      static constexpr unsigned int flagByte2B()   { return 0x2B; }
      static constexpr unsigned int killCodeByte() { return 0x2C; }
      static constexpr unsigned int wakeUpByte()   { return 0x2E; }
      static constexpr unsigned int rxList()       { return 0x30; }
      /// @endcond
    };

    struct Limit {
      static constexpr unsigned int nameLength()      { return 10; }
      static constexpr unsigned int rxListMaxEntries() { return 32; }
    };

    /** Decodes a 4-byte BCD little-endian frequency (value x 10 Hz) to Frequency. */
    static Frequency decodeBCDFrequency(const uint8_t *data);
    /** Encodes a Frequency to 4-byte BCD little-endian. */
    static void encodeBCDFrequency(uint8_t *data, Frequency freq);
    /** Decodes a 2-byte CTCSS/DCS tone. */
    static SelectiveCall decodeTone(uint8_t lo, uint8_t hi);
    /** Encodes a SelectiveCall tone to 2 bytes. */
    static void encodeTone(const SelectiveCall &tone, uint8_t &lo, uint8_t &hi);
  };


  /** Implements the binary encoding of a priority contact (72 bytes).
   * @ingroup hd2 */
  class ContactElement : public Element
  {
  public:
    /** Contact types. */
    enum class Type : uint8_t {
      Group   = 0x04,
      Private = 0x05,
      All     = 0x06
    };

  protected:
    ContactElement(uint8_t *ptr, size_t size);

  public:
    ContactElement(uint8_t *ptr);

    bool isValid() const;
    void clear();

    static constexpr unsigned int size() { return 72; }

    /** Returns the DMR ID. */
    virtual uint32_t dmrId() const;
    /** Sets the DMR ID. */
    virtual void setDmrId(uint32_t id);

    /** Returns the contact type. */
    virtual Type type() const;
    /** Sets the contact type. */
    virtual void setType(Type t);

    /** Returns the contact name. */
    virtual QString name() const;
    /** Sets the contact name. */
    virtual void setName(const QString &name);

    /** Constructs a DMRContact from this element. */
    virtual DMRContact *toContactObj(Context &ctx, const ErrorStack &err=ErrorStack()) const;
    /** Encodes a DMRContact into this element. */
    virtual bool encode(DMRContact *contact, Context &ctx, const ErrorStack &err=ErrorStack());

  protected:
    struct Offset : Element::Offset {
      /// @cond DO_NOT_DOCUMENT
      static constexpr unsigned int dmrId()    { return 0x00; }
      static constexpr unsigned int type()     { return 0x04; }
      static constexpr unsigned int name()     { return 0x05; }
      static constexpr unsigned int city()     { return 0x15; }
      static constexpr unsigned int province() { return 0x25; }
      static constexpr unsigned int country()  { return 0x35; }
      /// @endcond
    };

    struct Limit {
      static constexpr unsigned int nameLength() { return 16; }
    };
  };


  /** Implements the binary encoding of a zone (tentative).
   * @ingroup hd2 */
  class ZoneElement : public Element
  {
  protected:
    ZoneElement(uint8_t *ptr, size_t size);

  public:
    ZoneElement(uint8_t *ptr);

    bool isValid() const;
    void clear();

    /** Returns the zone name. */
    virtual QString name() const;
    /** Sets the zone name. */
    virtual void setName(const QString &name);

    /** Returns the number of channel members. */
    virtual unsigned int memberCount() const;
    /** Returns the channel index at the given position. */
    virtual uint16_t member(unsigned int index) const;

    /** Constructs a Zone object. */
    virtual Zone *toZoneObj(Context &ctx, const ErrorStack &err=ErrorStack()) const;
    /** Links zone members. */
    virtual bool linkZoneObj(Zone *zone, Context &ctx, const ErrorStack &err=ErrorStack()) const;

  protected:
    struct Offset : Element::Offset {
      static constexpr unsigned int marker()  { return 0x00; }
      static constexpr unsigned int name()    { return 0x01; }
      static constexpr unsigned int members() { return 0x11; }
    };
    struct Limit {
      static constexpr unsigned int nameLength()   { return 16; }
      static constexpr unsigned int maxMembers()   { return 64; }
    };
  };


  /** Implements the binary encoding of an RX Group Alias (142 bytes).
   * @ingroup hd2 */
  class RxGroupAliasElement : public Element
  {
  protected:
    RxGroupAliasElement(uint8_t *ptr, size_t size);

  public:
    RxGroupAliasElement(uint8_t *ptr);

    bool isValid() const;
    void clear();

    static constexpr unsigned int size() { return 142; }

    /** Returns the group alias name. */
    virtual QString name() const;
    /** Returns the number of members. */
    virtual unsigned int memberCount() const;
    /** Returns the DMR ID at the given index. */
    virtual uint32_t member(unsigned int index) const;

  protected:
    struct Offset : Element::Offset {
      static constexpr unsigned int name()    { return 0x00; }
      static constexpr unsigned int unknown() { return 0x0A; }
      static constexpr unsigned int members() { return 0x0E; }
    };
    struct Limit {
      static constexpr unsigned int nameLength()  { return 10; }
      static constexpr unsigned int maxMembers()  { return 32; }
    };
  };


  /** Implements the binary encoding of the radio-wide settings.
   * Settings live in the settings region at radio addr 0x2900+.
   * @ingroup hd2 */
  class SettingsElement : public Element
  {
  protected:
    SettingsElement(uint8_t *ptr, size_t size);

  public:
    SettingsElement(uint8_t *ptr);

    /** Returns the squelch level (0-9). */
    virtual unsigned int squelch() const;
    /** Sets the squelch level. */
    virtual void setSquelch(unsigned int level);
    /** Returns true if voice prompts are enabled. */
    virtual bool voicePrompts() const;
    /** Returns true if roger beep is enabled. */
    virtual bool rogerBeep() const;
    /** Returns the backlight timeout in seconds (0=continuous). */
    virtual unsigned int backlightTimeout() const;
    /** Returns true if key beep is enabled. */
    virtual bool keyBeep() const;
    /** Returns the mic gain (-10 to +10). */
    virtual int micGain() const;
    /** Sets the mic gain. */
    virtual void setMicGain(int gain);
    /** Returns the brightness (1-10). */
    virtual unsigned int brightness() const;

    /** Decodes settings into a Config object. */
    virtual bool decode(Config *config, const ErrorStack &err=ErrorStack()) const;
    /** Encodes settings from a Config object. */
    virtual bool encode(Config *config, const ErrorStack &err=ErrorStack());

  protected:
    /** Offsets are relative to the start of the settings region (radio 0x2900). */
    struct Offset : Element::Offset {
      /// @cond DO_NOT_DOCUMENT
      static constexpr unsigned int squelch()     { return 0x70; }   // radio 0x2970
      static constexpr unsigned int flags2971()   { return 0x71; }   // voice/lock/roger
      static constexpr unsigned int backlight()   { return 0x72; }   // radio 0x2972
      static constexpr unsigned int flags2973()   { return 0x73; }   // battery saver/scan/radioDW/fmWorkMode
      static constexpr unsigned int flags2975()   { return 0x75; }   // beeps/zone name
      static constexpr unsigned int flags2977()   { return 0x77; }   // key beep/noise tail/password enable
      static constexpr unsigned int flags2979()   { return 0x79; }   // time format/language/radio functions
      static constexpr unsigned int fmWorkCh()    { return 0x7D; }   // radio 0x297D
      static constexpr unsigned int radioIdIdx()  { return 0xA3; }   // radio 0x29A3
      static constexpr unsigned int micGain()     { return 0x9B; }   // radio 0x299B
      static constexpr unsigned int brightness()  { return 0x9C; }   // radio 0x299C
      /// @endcond
    };
  };


  /** Implements the binary encoding of a single DTMF code (16 bytes).
   * Used for Self ID, Kill, Stun, Wake Up, BOT, EOT, and encode table entries.
   * Digits: 0x00-0x09 = 0-9, 0x0A-0x0D = A-D, 0x0E = *, 0x0F = #.
   * @ingroup hd2 */
  class DTMFCodeElement : public Element
  {
  protected:
    DTMFCodeElement(uint8_t *ptr, size_t size);
  public:
    DTMFCodeElement(uint8_t *ptr);
    static constexpr unsigned int size() { return 16; }

    /** Returns the number of valid digits. */
    unsigned int digitCount() const;
    /** Sets the digit count. */
    void setDigitCount(unsigned int count);
    /** Returns the digit at the given index (0-based). */
    uint8_t digit(unsigned int index) const;
    /** Sets the digit at the given index. */
    void setDigit(unsigned int index, uint8_t value);
    /** Returns the code as a human-readable string (0-9, A-D, *, #). */
    QString toString() const;
    /** Sets the code from a string. */
    void fromString(const QString &str);
    /** Clears the code (all 0xFF, count=0). */
    void clear();
  };


  /** Implements the DTMF configuration header (7 bytes at radio 0x4400).
   * @ingroup hd2 */
  class DTMFConfigElement : public Element
  {
  protected:
    DTMFConfigElement(uint8_t *ptr, size_t size);
  public:
    DTMFConfigElement(uint8_t *ptr);
    static constexpr unsigned int size() { return 7; }

    /** Returns the interval character as DTMF digit code (0x0A=A, etc). */
    uint8_t intervalCharacter() const;
    void setIntervalCharacter(uint8_t ch);

    /** Returns the group code (0xFF=OFF, else DTMF digit code). */
    uint8_t groupCode() const;
    void setGroupCode(uint8_t code);

    /** Returns the Self ID digit count. */
    unsigned int selfIdLength() const;
    void setSelfIdLength(unsigned int len);

    /** Returns the first digit time in ms. Encoding: value/10. */
    unsigned int firstDigitTime() const;
    void setFirstDigitTime(unsigned int ms);

    /** Returns the auto reset time in seconds (×10). Encoding: value*10. */
    double autoResetTime() const;
    void setAutoResetTime(double seconds);

    /** Returns the DTMF transmitting time in ms. Encoding: value/10. */
    unsigned int transmittingTime() const;
    void setTransmittingTime(unsigned int ms);

    /** Returns the time-lapse after enable in ms. Encoding: value/10. */
    unsigned int timeLapseAfterEnable() const;
    void setTimeLapseAfterEnable(unsigned int ms);

  protected:
    struct Offset : Element::Offset {
      static constexpr unsigned int intervalChar()   { return 0x00; }
      static constexpr unsigned int groupCode()      { return 0x01; }
      static constexpr unsigned int selfIdLen()      { return 0x02; }
      static constexpr unsigned int firstDigitTime() { return 0x03; }
      static constexpr unsigned int autoResetTime()  { return 0x04; }
      static constexpr unsigned int txTime()         { return 0x05; }
      static constexpr unsigned int timeLapse()      { return 0x06; }
    };
  };


  /** Implements the binary encoding of a radio ID entry (20 bytes).
   * Located in the table_4000 region.
   * @ingroup hd2 */
  class RadioIDElement : public Element
  {
  protected:
    RadioIDElement(uint8_t *ptr, size_t size);

  public:
    RadioIDElement(uint8_t *ptr);

    bool isValid() const;
    void clear();

    static constexpr unsigned int size() { return 20; }

    /** Limits. */
    struct Limit {
      static constexpr unsigned int nameLength() { return 16; }
      static constexpr unsigned int maxRadioIDs() { return 51; }  // 1024 bytes / 20 = 51
    };

    /** Returns the DMR ID. */
    virtual uint32_t dmrId() const;
    /** Sets the DMR ID. */
    virtual void setDmrId(uint32_t id);
    /** Returns the name. */
    virtual QString name() const;
    /** Sets the name. */
    virtual void setName(const QString &name);

  protected:
    struct Offset : Element::Offset {
      static constexpr unsigned int dmrId() { return 0x00; }
      static constexpr unsigned int name()  { return 0x04; }
    };
  };


public:
  /** Constructor. */
  explicit HD2Codeplug(QObject *parent=nullptr);

  Config *preprocess(Config *config, const ErrorStack &err=ErrorStack()) const;
  bool index(Config *config, Context &ctx, const ErrorStack &err=ErrorStack()) const;
  bool encode(Config *config, const Flags &flags, const ErrorStack &err=ErrorStack());
  bool decode(Config *config, const ErrorStack &err=ErrorStack());

public:
  /** Memory image offsets. */
  struct Offset {
    static constexpr unsigned int header()        { return 0x000000; }
    static constexpr unsigned int vfoConfig()     { return 0x000200; }
    static constexpr unsigned int settings()      { return 0x000580; }
    static constexpr unsigned int channels()      { return 0x003800; }
    static constexpr unsigned int zones()         { return 0x0A3800; }  // b1=0x31 block 0x2200, within table_21dx
    static constexpr unsigned int rxGroupAlias()  { return 0x099800; }
    static constexpr unsigned int bandLimits()    { return 0x000000; }  // VFO/header region, 16 bytes
    static constexpr unsigned int dtmfConfig()    { return 0x002080; }  // radio 0x4400, in settings region
    static constexpr unsigned int dtmfSelfId()   { return 0x00208A; }  // radio 0x440A, 6 digit bytes
    static constexpr unsigned int dtmfKill()     { return 0x002090; }  // radio 0x4410
    static constexpr unsigned int dtmfStun()     { return 0x0020A0; }  // radio 0x4420
    static constexpr unsigned int dtmfWakeUp()   { return 0x0020B0; }  // radio 0x4430
    static constexpr unsigned int dtmfBOT()      { return 0x0020C0; }  // radio 0x4440
    static constexpr unsigned int dtmfEOT()      { return 0x0020D0; }  // radio 0x4450
    static constexpr unsigned int dtmfEncTable() { return 0x0020F1; }  // radio 0x4471, 128×16 bytes
    static constexpr unsigned int radioIDs()      { return 0x001C80; }  // radio 0x4000 in settings region (b1=0x0F)
    static constexpr unsigned int table4000()     { return 0x0AD800; }  // b1=0x31 block 0x4000 (different address space)
    static constexpr unsigned int table428x()     { return 0x0ADC00; }
    static constexpr unsigned int totalSize()     { return 0x0AE800; }
  };

  /** Limits. */
  struct Limit {
    /** Max number of priority contacts (14 per block, ~72 blocks for contacts). */
    static constexpr unsigned int contactCount()  { return 1000; }
    /** Max number of channels. */
    static constexpr unsigned int channelCount()  { return 2940; }
    /** Max number of zones. */
    static constexpr unsigned int zoneCount()     { return 12; }
  };

protected:
  bool decodeElements(Context &ctx, const ErrorStack &err=ErrorStack());
  bool linkElements(Context &ctx, const ErrorStack &err=ErrorStack());
  bool encodeElements(Context &ctx, const ErrorStack &err=ErrorStack());

  /** Decodes contacts from the priority contacts blocks. */
  bool decodeContacts(Context &ctx, const ErrorStack &err=ErrorStack());
  /** Decodes channels from the channel blocks. */
  bool decodeChannels(Context &ctx, const ErrorStack &err=ErrorStack());
  /** Decodes zones from table_1dfx region. */
  bool decodeZones(Context &ctx, const ErrorStack &err=ErrorStack());
  /** Decodes radio IDs from table_4000 region. */
  bool decodeRadioIDs(Context &ctx, const ErrorStack &err=ErrorStack());
  /** Decodes radio-wide settings. */
  bool decodeSettings(Context &ctx, const ErrorStack &err=ErrorStack());
  /** Applies RX Group Alias names to deduplicated Rx Lists. */
  bool applyRxGroupAliasNames(Context &ctx, const ErrorStack &err=ErrorStack());

  /** Links channels (cross-references to contacts, groups, etc.). */
  bool linkChannels(Context &ctx, const ErrorStack &err=ErrorStack());
  /** Links zones to channels. */
  bool linkZones(Context &ctx, const ErrorStack &err=ErrorStack());

  /** Encodes contacts into the codeplug image. */
  bool encodeContacts(Context &ctx, const ErrorStack &err=ErrorStack());
  /** Encodes channels into the codeplug image. */
  bool encodeChannels(Context &ctx, const ErrorStack &err=ErrorStack());
  /** Encodes radio IDs into table_4000. */
  bool encodeRadioIDs(Context &ctx, const ErrorStack &err=ErrorStack());

  /** Rebuilds the dual channel-presence bitmap at vfo_config 0x0200.
   * Both copies (bm1 and bm2) must be identical; mismatch triggers kill state.
   * Bit clear = channel populated, bit set = empty. */
  void rebuildChannelBitmap();

  /** Offset of channels within the channels region (after priority contacts). */
  static constexpr unsigned int channelBlocksOffset() {
    // Priority contacts are in blocks 0x1B84..0x1BCB.
    // Channel blocks start at 0x1BCC.
    // Offset within region = (0x1BCC - 0x1B84) * 1024
    return (0x1BCC - 0x1B84) * 1024;
  }

  /** Number of channel blocks. */
  static constexpr unsigned int channelBlockCount() {
    return 0x1DCF - 0x1BCC + 1;
  }

  /** Number of contact blocks (before channels). */
  static constexpr unsigned int contactBlockCount() {
    return 0x1BCB - 0x1B84 + 1;
  }
};

#endif // HD2CODEPLUG_HH
