#include "hd2_codeplug.hh"
#include "hd2_extension.hh"
#include "logger.hh"
#include "zone.hh"
#include "config.hh"
#include "rxgrouplist.hh"
#include "radioid.hh"
#include "level.hh"

#include <QSet>
#include <QMap>
#include <QtEndian>


/* ********************************************************************************************* *
 * BCD frequency helpers
 *
 * HD2 stores frequencies as 4-byte BCD little-endian. The BCD value represents
 * the frequency in units of 10 Hz.
 * Example: 426.550 MHz = 42655 (in 10 Hz units)
 *   BCD of 42655 = 0x00042655
 *   Stored LE: [55] [26] [04] [00]
 * ********************************************************************************************* */
Frequency
HD2Codeplug::ChannelElement::decodeBCDFrequency(const uint8_t *data) {
  // Read 4 bytes as LE uint32, then decode BCD nibbles.
  uint32_t raw = qFromLittleEndian<uint32_t>(data);
  uint64_t value = 0;
  for (int i = 7; i >= 0; i--) {
    value = value * 10 + ((raw >> (i * 4)) & 0x0F);
  }
  // value is in units of 10 Hz.
  return Frequency::fromHz(value * 10);
}

void
HD2Codeplug::ChannelElement::encodeBCDFrequency(uint8_t *data, Frequency freq) {
  // Convert frequency to BCD value in units of 10 Hz.
  uint64_t value = freq.inHz() / 10;
  uint32_t bcd = 0;
  for (int i = 0; i < 8; i++) {
    bcd |= (value % 10) << (i * 4);
    value /= 10;
  }
  qToLittleEndian(bcd, data);
}


/* ********************************************************************************************* *
 * CTCSS/DCS tone helpers
 *
 * 2-byte encoding [lo] [hi]:
 *   CTCSS:      hi < 0x80, value = BCD(hi,lo) x 0.1 Hz
 *   DCS Normal: hi = 0x80 | leading_bcd_digit, lo = lower 2 BCD digits
 *   DCS Invert: hi = 0xC0 | leading_bcd_digit, lo = lower 2 BCD digits
 *   None:       FF FF
 * ********************************************************************************************* */
SelectiveCall
HD2Codeplug::ChannelElement::decodeTone(uint8_t lo, uint8_t hi) {
  if (lo == 0xFF && hi == 0xFF)
    return SelectiveCall();

  if (hi < 0x80) {
    // CTCSS: BCD(hi, lo) x 0.1 Hz
    unsigned int val = ((hi >> 4) & 0x0F) * 1000 +
                       (hi & 0x0F) * 100 +
                       ((lo >> 4) & 0x0F) * 10 +
                       (lo & 0x0F);
    double hz = val * 0.1;
    return SelectiveCall(hz);
  }

  // DCS: leading digit in low bits of hi, lower 2 digits in lo.
  // The code is stored as a decimal number that represents an octal code.
  bool inverted = (hi & 0xC0) == 0xC0;
  unsigned int leading = hi & 0x0F;
  unsigned int lower = ((lo >> 4) & 0x0F) * 10 + (lo & 0x0F);
  unsigned int decimalCode = leading * 100 + lower;
  // Convert decimal digits to octal value: e.g. 125 decimal digits -> octal 0125.
  unsigned int octalCode = (decimalCode / 100) * 64 + ((decimalCode / 10) % 10) * 8 + (decimalCode % 10);

  return SelectiveCall(octalCode, inverted);
}

void
HD2Codeplug::ChannelElement::encodeTone(const SelectiveCall &tone, uint8_t &lo, uint8_t &hi) {
  if (! tone.isValid()) {
    lo = 0xFF;
    hi = 0xFF;
    return;
  }

  if (tone.isCTCSS()) {
    // Encode as BCD x 0.1 Hz
    unsigned int val = tone.mHz() / 100;  // mHz -> 0.1 Hz units
    hi = ((val / 1000) << 4) | ((val / 100) % 10);
    lo = (((val / 10) % 10) << 4) | (val % 10);
    return;
  }

  if (tone.isDCS()) {
    // Convert octal code back to decimal digits for BCD encoding.
    unsigned int octal = tone.octalCode();
    unsigned int d2 = (octal >> 6) & 0x07;
    unsigned int d1 = (octal >> 3) & 0x07;
    unsigned int d0 = octal & 0x07;
    unsigned int decimalCode = d2 * 100 + d1 * 10 + d0;
    unsigned int leading = decimalCode / 100;
    unsigned int lower = decimalCode % 100;
    lo = ((lower / 10) << 4) | (lower % 10);
    hi = (tone.isInverted() ? 0xC0 : 0x80) | (leading & 0x0F);
    return;
  }

  lo = 0xFF;
  hi = 0xFF;
}


/* ********************************************************************************************* *
 * Implementation of HD2Codeplug::ChannelElement
 * ********************************************************************************************* */
HD2Codeplug::ChannelElement::ChannelElement(uint8_t *ptr, size_t size)
  : Element(ptr, size)
{
  // pass...
}

HD2Codeplug::ChannelElement::ChannelElement(uint8_t *ptr)
  : Element(ptr, ChannelElement::size())
{
  // pass...
}

bool
HD2Codeplug::ChannelElement::isValid() const {
  // Populated slots have marker = 0xFFFFFFFF and a recognizable mode.
  // Deleted/empty slots are 0xFF-filled (marker=0xFFFFFFFF, mode=0xFFFFFFFF).
  if (getUInt32_le(Offset::marker()) != 0xFFFFFFFF)
    return false;
  uint32_t mode = getUInt32_le(Offset::modeFlags());
  if (mode == static_cast<uint32_t>(Mode::DMR) || mode == static_cast<uint32_t>(Mode::FM))
    return true;
  // 0xFF-filled slot — deleted channel, skip it.
  if (mode == 0xFFFFFFFF)
    return false;
  // Unknown mode — treat as invalid to be safe.
  return false;
}

void
HD2Codeplug::ChannelElement::clear() {
  // Empty slots must be all 0xFF. The marker 0xFFFFFFFF with mode 0xFFFFFFFF
  // is treated as empty by the firmware (isValid returns false for mode=0xFFFFFFFF).
  memset(_data, 0xFF, ChannelElement::size());
}

bool
HD2Codeplug::ChannelElement::isFM() const {
  return getUInt32_le(Offset::modeFlags()) == static_cast<uint32_t>(Mode::FM);
}

bool
HD2Codeplug::ChannelElement::isDMR() const {
  return getUInt32_le(Offset::modeFlags()) == static_cast<uint32_t>(Mode::DMR);
}

QString
HD2Codeplug::ChannelElement::name() const {
  return readASCII(Offset::channelName(), Limit::nameLength(), 0x00);
}

void
HD2Codeplug::ChannelElement::setName(const QString &name) {
  writeASCII(Offset::channelName(), name, Limit::nameLength(), 0x00);
}

Frequency
HD2Codeplug::ChannelElement::rxFrequency() const {
  return decodeBCDFrequency(_data + Offset::rxFreq());
}

void
HD2Codeplug::ChannelElement::setRXFrequency(Frequency freq) {
  encodeBCDFrequency(_data + Offset::rxFreq(), freq);
}

Frequency
HD2Codeplug::ChannelElement::txFrequency() const {
  return decodeBCDFrequency(_data + Offset::txFreq());
}

void
HD2Codeplug::ChannelElement::setTXFrequency(Frequency freq) {
  encodeBCDFrequency(_data + Offset::txFreq(), freq);
}

uint32_t
HD2Codeplug::ChannelElement::contactDmrId() const {
  return getUInt32_le(Offset::contact());
}

void
HD2Codeplug::ChannelElement::setContactDmrId(uint32_t id) {
  setUInt32_le(Offset::contact(), id);
}

Channel::Power
HD2Codeplug::ChannelElement::power() const {
  uint8_t b21 = getUInt8(Offset::powerByte1());
  uint8_t b29 = getUInt8(Offset::flagByte29());
  uint8_t p1 = (b21 >> 2) & 0x03;  // bits 3:2
  bool extraLowBit = (b29 & 0x08) != 0;  // bit 3

  if (extraLowBit && p1 == 0x01)
    return Channel::Power::Min;   // Extra Low
  switch (p1) {
  case 0x00: return Channel::Power::Low;
  case 0x01: return Channel::Power::Mid;
  case 0x02: return Channel::Power::High;
  default:   return Channel::Power::Mid;
  }
}

void
HD2Codeplug::ChannelElement::setPower(Channel::Power pwr) {
  uint8_t b21 = getUInt8(Offset::powerByte1()) & ~0x0C;
  uint8_t b29 = getUInt8(Offset::flagByte29()) & ~0x08;

  switch (pwr) {
  case Channel::Power::Min:
    b21 |= 0x04;  // p1 = 0x01
    b29 |= 0x08;  // extra low bit
    break;
  case Channel::Power::Low:
    // p1 = 0x00, extra = 0
    break;
  case Channel::Power::Mid:
    b21 |= 0x04;  // p1 = 0x01
    break;
  case Channel::Power::High:
  case Channel::Power::Max:
    b21 |= 0x08;  // p1 = 0x02
    break;
  }

  setUInt8(Offset::powerByte1(), b21);
  setUInt8(Offset::flagByte29(), b29);
}

unsigned int
HD2Codeplug::ChannelElement::colorCode() const {
  return (getUInt8(Offset::ccTsMode()) >> 4) & 0x0F;
}

void
HD2Codeplug::ChannelElement::setColorCode(unsigned int cc) {
  uint8_t val = getUInt8(Offset::ccTsMode());
  val = (val & 0x0F) | ((cc & 0x0F) << 4);
  setUInt8(Offset::ccTsMode(), val);
}

DMRChannel::TimeSlot
HD2Codeplug::ChannelElement::timeSlot() const {
  return (getUInt8(Offset::ccTsMode()) & 0x01)
      ? DMRChannel::TimeSlot::TS2 : DMRChannel::TimeSlot::TS1;
}

void
HD2Codeplug::ChannelElement::setTimeSlot(DMRChannel::TimeSlot ts) {
  uint8_t val = getUInt8(Offset::ccTsMode());
  if (DMRChannel::TimeSlot::TS2 == ts)
    val |= 0x01;
  else
    val &= ~0x01;
  setUInt8(Offset::ccTsMode(), val);
}

FMChannel::Bandwidth
HD2Codeplug::ChannelElement::bandwidth() const {
  return (getUInt8(Offset::flagByte29()) & 0x40)
      ? FMChannel::Bandwidth::Wide : FMChannel::Bandwidth::Narrow;
}

void
HD2Codeplug::ChannelElement::setBandwidth(FMChannel::Bandwidth bw) {
  uint8_t val = getUInt8(Offset::flagByte29());
  if (FMChannel::Bandwidth::Wide == bw)
    val |= 0x40;
  else
    val &= ~0x40;
  setUInt8(Offset::flagByte29(), val);
}

SelectiveCall
HD2Codeplug::ChannelElement::rxTone() const {
  return decodeTone(getUInt8(Offset::rxToneLo()), getUInt8(Offset::rxToneHi()));
}

void
HD2Codeplug::ChannelElement::setRXTone(const SelectiveCall &tone) {
  uint8_t lo, hi;
  encodeTone(tone, lo, hi);
  setUInt8(Offset::rxToneLo(), lo);
  setUInt8(Offset::rxToneHi(), hi);
}

SelectiveCall
HD2Codeplug::ChannelElement::txTone() const {
  return decodeTone(getUInt8(Offset::txToneLo()), getUInt8(Offset::txToneHi()));
}

void
HD2Codeplug::ChannelElement::setTXTone(const SelectiveCall &tone) {
  uint8_t lo, hi;
  encodeTone(tone, lo, hi);
  setUInt8(Offset::txToneLo(), lo);
  setUInt8(Offset::txToneHi(), hi);
}

HD2Codeplug::ChannelElement::BusyLock
HD2Codeplug::ChannelElement::busyLock() const {
  return static_cast<BusyLock>((getUInt8(Offset::flagByte2B()) >> 6) & 0x03);
}

void
HD2Codeplug::ChannelElement::setBusyLock(BusyLock bl) {
  uint8_t val = getUInt8(Offset::flagByte2B()) & 0x3F;
  val |= (static_cast<uint8_t>(bl) & 0x03) << 6;
  setUInt8(Offset::flagByte2B(), val);
}

// ── HD2-specific per-channel fields ──

bool
HD2Codeplug::ChannelElement::workAlone() const {
  return (getUInt8(Offset::flagByte20()) & 0x40) != 0;
}

void
HD2Codeplug::ChannelElement::setWorkAlone(bool on) {
  uint8_t val = getUInt8(Offset::flagByte20());
  if (on) val |= 0x40; else val &= ~0x40;
  setUInt8(Offset::flagByte20(), val);
}

bool
HD2Codeplug::ChannelElement::talkaround() const {
  return (getUInt8(Offset::powerByte1()) & 0x02) != 0;
}

void
HD2Codeplug::ChannelElement::setTalkaround(bool on) {
  uint8_t val = getUInt8(Offset::powerByte1());
  if (on) val |= 0x02; else val &= ~0x02;
  setUInt8(Offset::powerByte1(), val);
}

bool
HD2Codeplug::ChannelElement::relay() const {
  return (getUInt8(Offset::powerByte1()) & 0x80) != 0;
}

void
HD2Codeplug::ChannelElement::setRelay(bool on) {
  uint8_t val = getUInt8(Offset::powerByte1());
  if (on) val |= 0x80; else val &= ~0x80;
  setUInt8(Offset::powerByte1(), val);
}

bool
HD2Codeplug::ChannelElement::scanAdd() const {
  return (getUInt8(Offset::powerByte1()) & 0x01) != 0;
}

void
HD2Codeplug::ChannelElement::setScanAdd(bool on) {
  uint8_t val = getUInt8(Offset::powerByte1());
  if (on) val |= 0x01; else val &= ~0x01;
  setUInt8(Offset::powerByte1(), val);
}

bool
HD2Codeplug::ChannelElement::fixedKeyDecrypt() const {
  return (getUInt8(Offset::flagByte11()) & 0x20) != 0;
}

void
HD2Codeplug::ChannelElement::setFixedKeyDecrypt(bool on) {
  uint8_t val = getUInt8(Offset::flagByte11());
  if (on) val |= 0x20; else val &= ~0x20;
  setUInt8(Offset::flagByte11(), val);
}

HD2Codeplug::ChannelElement::PttId
HD2Codeplug::ChannelElement::pttId() const {
  return static_cast<PttId>(getUInt8(Offset::flagByte11()) & 0x03);
}

void
HD2Codeplug::ChannelElement::setPttId(PttId mode) {
  uint8_t val = getUInt8(Offset::flagByte11()) & ~0x03;
  val |= static_cast<uint8_t>(mode) & 0x03;
  setUInt8(Offset::flagByte11(), val);
}

uint8_t
HD2Codeplug::ChannelElement::killCode() const {
  return getUInt8(Offset::killCodeByte());
}

void
HD2Codeplug::ChannelElement::setKillCode(uint8_t index) {
  setUInt8(Offset::killCodeByte(), index);
}

uint8_t
HD2Codeplug::ChannelElement::wakeUpCode() const {
  return getUInt8(Offset::wakeUpByte());
}

void
HD2Codeplug::ChannelElement::setWakeUpCode(uint8_t index) {
  setUInt8(Offset::wakeUpByte(), index);
}

HD2Codeplug::ChannelElement::TxAuthAnalog
HD2Codeplug::ChannelElement::txAuthorityAnalog() const {
  return static_cast<TxAuthAnalog>((getUInt8(Offset::flagByte29()) >> 4) & 0x03);
}

void
HD2Codeplug::ChannelElement::setTxAuthorityAnalog(TxAuthAnalog auth) {
  uint8_t val = getUInt8(Offset::flagByte29()) & ~0x30;
  val |= (static_cast<uint8_t>(auth) & 0x03) << 4;
  setUInt8(Offset::flagByte29(), val);
}

unsigned int
HD2Codeplug::ChannelElement::gpsTimingReport() const {
  uint8_t raw = getUInt8(Offset::gpsTimingRpt());
  if (raw == 0) return 0;  // OFF
  return raw * 10 + 20;
}

void
HD2Codeplug::ChannelElement::setGpsTimingReport(unsigned int seconds) {
  if (seconds == 0) {
    setUInt8(Offset::gpsTimingRpt(), 0);
  } else {
    setUInt8(Offset::gpsTimingRpt(), (seconds - 20) / 10);
  }
}

uint8_t
HD2Codeplug::ChannelElement::dtmfCodeIndex() const {
  return getUInt8(Offset::modeFlags()) & 0x7F;
}

void
HD2Codeplug::ChannelElement::setDtmfCodeIndex(uint8_t index) {
  uint8_t val = getUInt8(Offset::modeFlags()) & ~0x7F;
  val |= index & 0x7F;
  setUInt8(Offset::modeFlags(), val);
}

unsigned int
HD2Codeplug::ChannelElement::rxListCount() const {
  unsigned int count = 0;
  for (unsigned int i = 0; i < Limit::rxListMaxEntries(); i++) {
    uint32_t id = getUInt32_le(Offset::rxList() + i * 4);
    if (id == 0xFFFFFFFF)
      break;
    count++;
  }
  return count;
}

uint32_t
HD2Codeplug::ChannelElement::rxListEntry(unsigned int index) const {
  return getUInt32_le(Offset::rxList() + index * 4);
}

void
HD2Codeplug::ChannelElement::clearRxList() {
  for (unsigned int i = 0; i < Limit::rxListMaxEntries(); i++)
    setUInt32_le(Offset::rxList() + i * 4, 0xFFFFFFFF);
}

bool
HD2Codeplug::ChannelElement::appendRxListEntry(uint32_t dmrId) {
  for (unsigned int i = 0; i < Limit::rxListMaxEntries(); i++) {
    if (getUInt32_le(Offset::rxList() + i * 4) == 0xFFFFFFFF) {
      setUInt32_le(Offset::rxList() + i * 4, dmrId);
      // Terminate the list.
      if (i + 1 < Limit::rxListMaxEntries())
        setUInt32_le(Offset::rxList() + (i + 1) * 4, 0xFFFFFFFF);
      return true;
    }
  }
  return false;
}


Channel *
HD2Codeplug::ChannelElement::toChannelObj(Context &ctx, const ErrorStack &err) const {
  Q_UNUSED(ctx);

  if (isFM()) {
    FMChannel *ch = new FMChannel();
    ch->setName(name());
    ch->setRXFrequency(rxFrequency());
    ch->setTXFrequency(txFrequency());
    ch->setPower(power());
    ch->setBandwidth(bandwidth());
    ch->setRXTone(rxTone());
    ch->setTXTone(txTone());

    // Map busy lock to FM admit criterion.
    switch (busyLock()) {
    case BusyLock::Forbid:
    case BusyLock::Impolite:
      ch->setAdmit(FMChannel::Admit::Always);
      break;
    case BusyLock::PoliteToCC:
      ch->setAdmit(FMChannel::Admit::Tone);
      break;
    case BusyLock::PoliteToAll:
      ch->setAdmit(FMChannel::Admit::Free);
      break;
    }

    // Populate HD2-specific extension.
    {
      HD2ChannelExtension *ext = new HD2ChannelExtension(ch);
      ext->setWorkAlone(workAlone());
      ext->setTalkaround(talkaround());
      ext->setRelay(relay());
      ext->setScanAdd(scanAdd());
      ext->setFixedKeyDecrypt(fixedKeyDecrypt());
      ext->setPttId(static_cast<unsigned int>(pttId()));
      ext->setKillCodeIndex(killCode());
      ext->setWakeUpCodeIndex(wakeUpCode());
      ext->setTxAuthorityAnalog(static_cast<unsigned int>(txAuthorityAnalog()));
      ext->setGpsTimingReport(gpsTimingReport());
      ext->setDtmfCodeIndex(dtmfCodeIndex());
      ext->enableGPS((getUInt8(Offset::flagByte20()) & 0x80) != 0);
      ext->enableTxGPS((getUInt8(Offset::flagByte20()) & 0x10) != 0);
      ext->enableRxGPSInfo((getUInt8(Offset::flagByte2B()) & 0x20) != 0);
      ext->enablePromiscuous((getUInt8(Offset::flagByte29()) & 0x01) != 0);
      ext->enableRxAllColorCodes((getUInt8(Offset::flagByte29()) & 0x01) != 0);
      ext->enableRxAllPrivateCalls((getUInt8(Offset::flagByte11()) & 0x40) != 0);
      ch->setHD2ChannelExtension(ext);
    }

    return ch;
  }

  if (isDMR()) {
    DMRChannel *ch = new DMRChannel();
    ch->setName(name());
    ch->setRXFrequency(rxFrequency());
    ch->setTXFrequency(txFrequency());
    ch->setPower(power());
    ch->setColorCode(colorCode());
    ch->setTimeSlot(timeSlot());

    // Map busy lock to DMR admit criterion.
    switch (busyLock()) {
    case BusyLock::Forbid:
    case BusyLock::Impolite:
      ch->setAdmit(DMRChannel::Admit::Always);
      break;
    case BusyLock::PoliteToCC:
      ch->setAdmit(DMRChannel::Admit::ColorCode);
      break;
    case BusyLock::PoliteToAll:
      ch->setAdmit(DMRChannel::Admit::Free);
      break;
    }

    // Populate HD2-specific extension.
    {
      HD2ChannelExtension *ext = new HD2ChannelExtension(ch);
      ext->setWorkAlone(workAlone());
      ext->setTalkaround(talkaround());
      ext->setRelay(relay());
      ext->setScanAdd(scanAdd());
      ext->setFixedKeyDecrypt(fixedKeyDecrypt());
      ext->setPttId(static_cast<unsigned int>(pttId()));
      ext->setKillCodeIndex(killCode());
      ext->setWakeUpCodeIndex(wakeUpCode());
      ext->setTxAuthorityAnalog(static_cast<unsigned int>(txAuthorityAnalog()));
      ext->setGpsTimingReport(gpsTimingReport());
      ext->setDtmfCodeIndex(dtmfCodeIndex());
      ext->enableGPS((getUInt8(Offset::flagByte20()) & 0x80) != 0);
      ext->enableTxGPS((getUInt8(Offset::flagByte20()) & 0x10) != 0);
      ext->enableRxGPSInfo((getUInt8(Offset::flagByte2B()) & 0x20) != 0);
      ext->enablePromiscuous((getUInt8(Offset::flagByte29()) & 0x01) != 0);
      ext->enableRxAllColorCodes((getUInt8(Offset::flagByte29()) & 0x01) != 0);
      ext->enableRxAllPrivateCalls((getUInt8(Offset::flagByte11()) & 0x40) != 0);
      ch->setHD2ChannelExtension(ext);
    }

    return ch;
  }

  errMsg(err) << "Unknown channel mode flags 0x"
              << QString::number(getUInt32_le(Offset::modeFlags()), 16);
  return nullptr;
}

bool
HD2Codeplug::ChannelElement::linkChannelObj(Channel *channel, Context &ctx,
                                            const ErrorStack &err) const {
  Q_UNUSED(err);

  if (channel->is<DMRChannel>()) {
    DMRChannel *dmr = channel->as<DMRChannel>();

    // Link transmit contact by DMR ID.
    uint32_t cid = contactDmrId();
    if (cid != 0 && cid != 0xFFFFFFFF) {
      // Search for a matching contact in the config.
      for (int i = 0; i < ctx.config()->contacts()->count(); i++) {
        DMRContact *contact = ctx.config()->contacts()->get(i)->as<DMRContact>();
        if (contact && contact->number() == cid) {
          dmr->setContact(contact);
          break;
        }
      }
    }

    // Link inline RX list: find or create a matching RXGroupList.
    unsigned int rxCount = rxListCount();
    if (rxCount > 0) {
      // Collect DMR IDs for this channel's RX list.
      QList<uint32_t> ids;
      for (unsigned int i = 0; i < rxCount; i++)
        ids.append(rxListEntry(i));

      // Search for an existing RXGroupList with the same set of contacts.
      RXGroupList *match = nullptr;
      for (int g = 0; g < ctx.config()->rxGroupLists()->count(); g++) {
        RXGroupList *grp = ctx.config()->rxGroupLists()->list(g);
        if ((unsigned int)grp->count() != rxCount)
          continue;
        bool same = true;
        for (int c = 0; c < grp->count(); c++) {
          DMRContact *contact = grp->contact(c);
          if (!contact || contact->number() != static_cast<unsigned int>(ids[c])) {
            same = false;
            break;
          }
        }
        if (same) {
          match = grp;
          break;
        }
      }

      if (! match) {
        // Create a new RXGroupList.
        match = new RXGroupList();
        match->setName(QString("RxList %1").arg(ctx.config()->rxGroupLists()->count() + 1));
        for (uint32_t id : ids) {
          // Find the contact with this DMR ID.
          for (int i = 0; i < ctx.config()->contacts()->count(); i++) {
            DMRContact *contact = ctx.config()->contacts()->get(i)->as<DMRContact>();
            if (contact && contact->number() == id) {
              match->addContact(contact);
              break;
            }
          }
        }
        ctx.config()->rxGroupLists()->add(match);
      }

      dmr->setGroupList(match);
    }
  }

  return true;
}

bool
HD2Codeplug::ChannelElement::encode(Channel *channel, Context &ctx, const ErrorStack &err) {
  Q_UNUSED(err);

  // Set marker for populated slot.
  setUInt32_le(Offset::marker(), 0xFFFFFFFF);

  setName(channel->name());
  setRXFrequency(channel->rxFrequency());
  setTXFrequency(channel->txFrequency());
  setPower(channel->power());

  if (channel->is<FMChannel>()) {
    FMChannel *fm = channel->as<FMChannel>();
    setUInt32_le(Offset::modeFlags(), static_cast<uint32_t>(Mode::FM));
    setBandwidth(fm->bandwidth());
    setRXTone(fm->rxTone());
    setTXTone(fm->txTone());

    switch (fm->admit()) {
    case FMChannel::Admit::Always:
      setBusyLock(BusyLock::Forbid);
      break;
    case FMChannel::Admit::Tone:
      setBusyLock(BusyLock::PoliteToCC);
      break;
    case FMChannel::Admit::Free:
      setBusyLock(BusyLock::PoliteToAll);
      break;
    }
  } else if (channel->is<DMRChannel>()) {
    DMRChannel *dmr = channel->as<DMRChannel>();
    setUInt32_le(Offset::modeFlags(), static_cast<uint32_t>(Mode::DMR));
    setColorCode(dmr->colorCode());
    setTimeSlot(dmr->timeSlot());

    // Encode transmit contact.
    if (dmr->contact())
      setContactDmrId(dmr->contact()->number());
    else
      setContactDmrId(0);

    switch (dmr->admit()) {
    case DMRChannel::Admit::Always:
      setBusyLock(BusyLock::Forbid);
      break;
    case DMRChannel::Admit::ColorCode:
      setBusyLock(BusyLock::PoliteToCC);
      break;
    case DMRChannel::Admit::Free:
      setBusyLock(BusyLock::PoliteToAll);
      break;
    }

    // Encode inline RX list.
    clearRxList();
    if (dmr->groupList()) {
      for (int i = 0; i < dmr->groupList()->count(); i++) {
        DMRContact *contact = dmr->groupList()->contact(i);
        if (contact)
          appendRxListEntry(contact->number());
      }
    }

  }

  // Encode HD2-specific extension fields (common to FM and DMR).
  HD2ChannelExtension *ext = channel->hd2ChannelExtension();
  if (ext) {
    setWorkAlone(ext->workAlone());
    setTalkaround(ext->talkaround());
    setRelay(ext->relay());
    setScanAdd(ext->scanAdd());
    setFixedKeyDecrypt(ext->fixedKeyDecrypt());
    setPttId(static_cast<PttId>(ext->pttId()));
    setKillCode(ext->killCodeIndex());
    setWakeUpCode(ext->wakeUpCodeIndex());
    setTxAuthorityAnalog(static_cast<TxAuthAnalog>(ext->txAuthorityAnalog()));
    setGpsTimingReport(ext->gpsTimingReport());
    setDtmfCodeIndex(ext->dtmfCodeIndex());

    // GPS flags at +0x20
    uint8_t f20 = getUInt8(Offset::flagByte20());
    if (ext->gpsEnabled()) f20 |= 0x80; else f20 &= ~0x80;
    if (ext->txGPS()) f20 |= 0x10; else f20 &= ~0x10;
    setUInt8(Offset::flagByte20(), f20);

    // RxGPSInfo at +0x2B bit 5
    uint8_t f2b = getUInt8(Offset::flagByte2B());
    if (ext->rxGPSInfo()) f2b |= 0x20; else f2b &= ~0x20;
    setUInt8(Offset::flagByte2B(), f2b);

    // Promiscuous / RxAllCC at +0x29 bit 0
    uint8_t f29 = getUInt8(Offset::flagByte29());
    if (ext->promiscuous() || ext->rxAllColorCodes()) f29 |= 0x01; else f29 &= ~0x01;
    setUInt8(Offset::flagByte29(), f29);

    // RxAllPrivateCalls at +0x11 bit 6
    uint8_t f11 = getUInt8(Offset::flagByte11());
    if (ext->rxAllPrivateCalls()) f11 |= 0x40; else f11 &= ~0x40;
    setUInt8(Offset::flagByte11(), f11);
  }

  Q_UNUSED(ctx);
  return true;
}


/* ********************************************************************************************* *
 * Implementation of HD2Codeplug::DTMFCodeElement
 * ********************************************************************************************* */
HD2Codeplug::DTMFCodeElement::DTMFCodeElement(uint8_t *ptr, size_t size)
  : Element(ptr, size)
{}

HD2Codeplug::DTMFCodeElement::DTMFCodeElement(uint8_t *ptr)
  : Element(ptr, DTMFCodeElement::size())
{}

unsigned int
HD2Codeplug::DTMFCodeElement::digitCount() const {
  return getUInt8(0x0E);
}

void
HD2Codeplug::DTMFCodeElement::setDigitCount(unsigned int count) {
  setUInt8(0x0E, count & 0xFF);
}

uint8_t
HD2Codeplug::DTMFCodeElement::digit(unsigned int index) const {
  if (index >= 14) return 0xFF;
  return getUInt8(index);
}

void
HD2Codeplug::DTMFCodeElement::setDigit(unsigned int index, uint8_t value) {
  if (index < 14)
    setUInt8(index, value);
}

QString
HD2Codeplug::DTMFCodeElement::toString() const {
  static const char map[] = "0123456789ABCD*#";
  QString result;
  unsigned int count = digitCount();
  for (unsigned int i = 0; i < count && i < 14; i++) {
    uint8_t d = digit(i);
    if (d <= 0x0F)
      result.append(map[d]);
  }
  return result;
}

void
HD2Codeplug::DTMFCodeElement::fromString(const QString &str) {
  clear();
  unsigned int count = 0;
  for (int i = 0; i < str.length() && count < 14; i++) {
    QChar c = str[i].toUpper();
    uint8_t val = 0xFF;
    if (c >= '0' && c <= '9')      val = c.toLatin1() - '0';
    else if (c >= 'A' && c <= 'D') val = 0x0A + (c.toLatin1() - 'A');
    else if (c == '*')             val = 0x0E;
    else if (c == '#')             val = 0x0F;
    if (val != 0xFF) {
      setDigit(count, val);
      count++;
    }
  }
  setDigitCount(count);
}

void
HD2Codeplug::DTMFCodeElement::clear() {
  memset(_data, 0x00, 14);
  setDigitCount(0);
  setUInt8(0x0F, 0x00);
}


/* ********************************************************************************************* *
 * Implementation of HD2Codeplug::DTMFConfigElement
 * ********************************************************************************************* */
HD2Codeplug::DTMFConfigElement::DTMFConfigElement(uint8_t *ptr, size_t size)
  : Element(ptr, size)
{}

HD2Codeplug::DTMFConfigElement::DTMFConfigElement(uint8_t *ptr)
  : Element(ptr, DTMFConfigElement::size())
{}

uint8_t HD2Codeplug::DTMFConfigElement::intervalCharacter() const {
  return getUInt8(Offset::intervalChar());
}
void HD2Codeplug::DTMFConfigElement::setIntervalCharacter(uint8_t ch) {
  setUInt8(Offset::intervalChar(), ch);
}

uint8_t HD2Codeplug::DTMFConfigElement::groupCode() const {
  return getUInt8(Offset::groupCode());
}
void HD2Codeplug::DTMFConfigElement::setGroupCode(uint8_t code) {
  setUInt8(Offset::groupCode(), code);
}

unsigned int HD2Codeplug::DTMFConfigElement::selfIdLength() const {
  return getUInt8(Offset::selfIdLen());
}
void HD2Codeplug::DTMFConfigElement::setSelfIdLength(unsigned int len) {
  setUInt8(Offset::selfIdLen(), len);
}

unsigned int HD2Codeplug::DTMFConfigElement::firstDigitTime() const {
  return getUInt8(Offset::firstDigitTime()) * 10;
}
void HD2Codeplug::DTMFConfigElement::setFirstDigitTime(unsigned int ms) {
  setUInt8(Offset::firstDigitTime(), ms / 10);
}

double HD2Codeplug::DTMFConfigElement::autoResetTime() const {
  return getUInt8(Offset::autoResetTime()) / 10.0;
}
void HD2Codeplug::DTMFConfigElement::setAutoResetTime(double seconds) {
  setUInt8(Offset::autoResetTime(), static_cast<uint8_t>(seconds * 10));
}

unsigned int HD2Codeplug::DTMFConfigElement::transmittingTime() const {
  return getUInt8(Offset::txTime()) * 10;
}
void HD2Codeplug::DTMFConfigElement::setTransmittingTime(unsigned int ms) {
  setUInt8(Offset::txTime(), ms / 10);
}

unsigned int HD2Codeplug::DTMFConfigElement::timeLapseAfterEnable() const {
  return getUInt8(Offset::timeLapse()) * 10;
}
void HD2Codeplug::DTMFConfigElement::setTimeLapseAfterEnable(unsigned int ms) {
  setUInt8(Offset::timeLapse(), ms / 10);
}


/* ********************************************************************************************* *
 * Implementation of HD2Codeplug::ContactElement
 * ********************************************************************************************* */
HD2Codeplug::ContactElement::ContactElement(uint8_t *ptr, size_t size)
  : Element(ptr, size)
{
  // pass...
}

HD2Codeplug::ContactElement::ContactElement(uint8_t *ptr)
  : Element(ptr, ContactElement::size())
{
  // pass...
}

bool
HD2Codeplug::ContactElement::isValid() const {
  uint32_t id = getUInt32_le(Offset::dmrId());
  // Empty/unused slots are zero-filled or 0xFF-filled.
  if (id == 0x00000000)
    return false;
  if (id == 0xFFFFFFFF) {
    // All-call uses 0xFFFFFFFF but type must be 0x06 (All).
    return getUInt8(Offset::type()) == static_cast<uint8_t>(Type::All);
  }
  // Valid type check: must be Group (4), Private (5), or All (6).
  uint8_t t = getUInt8(Offset::type());
  return (t >= 0x04 && t <= 0x06);
}

void
HD2Codeplug::ContactElement::clear() {
  memset(_data, 0x00, ContactElement::size());
}

uint32_t
HD2Codeplug::ContactElement::dmrId() const {
  return getUInt32_le(Offset::dmrId());
}

void
HD2Codeplug::ContactElement::setDmrId(uint32_t id) {
  setUInt32_le(Offset::dmrId(), id);
}

HD2Codeplug::ContactElement::Type
HD2Codeplug::ContactElement::type() const {
  return static_cast<Type>(getUInt8(Offset::type()));
}

void
HD2Codeplug::ContactElement::setType(Type t) {
  setUInt8(Offset::type(), static_cast<uint8_t>(t));
}

QString
HD2Codeplug::ContactElement::name() const {
  return readASCII(Offset::name(), Limit::nameLength(), 0x00);
}

void
HD2Codeplug::ContactElement::setName(const QString &name) {
  writeASCII(Offset::name(), name, Limit::nameLength(), 0x00);
}

DMRContact *
HD2Codeplug::ContactElement::toContactObj(Context &ctx, const ErrorStack &err) const {
  Q_UNUSED(ctx);
  Q_UNUSED(err);

  DMRContact::Type ctype;
  switch (type()) {
  case Type::Group:   ctype = DMRContact::GroupCall; break;
  case Type::Private: ctype = DMRContact::PrivateCall; break;
  case Type::All:     ctype = DMRContact::AllCall; break;
  default:            ctype = DMRContact::GroupCall; break;
  }

  uint32_t id = dmrId();
  if (id == 0xFFFFFFFF)
    id = 0;  // All call uses 0xFFFFFFFF in binary but 0 in QDMR.

  DMRContact *contact = new DMRContact(ctype, name(), id);
  return contact;
}

bool
HD2Codeplug::ContactElement::encode(DMRContact *contact, Context &ctx, const ErrorStack &err) {
  Q_UNUSED(ctx);
  Q_UNUSED(err);

  setDmrId(contact->number() == 0 ? 0xFFFFFFFF : contact->number());
  setName(contact->name());

  switch (contact->type()) {
  case DMRContact::GroupCall:   setType(Type::Group); break;
  case DMRContact::PrivateCall: setType(Type::Private); break;
  case DMRContact::AllCall:     setType(Type::All); break;
  }

  // Pad the city/province/country fields with zeros.
  memset(_data + Offset::city(), 0x00, 16);
  memset(_data + Offset::province(), 0x00, 16);
  memset(_data + Offset::country(), 0x00, 16);
  // Set 3-byte terminator.
  memset(_data + 0x45, 0xFF, 3);

  return true;
}


/* ********************************************************************************************* *
 * Implementation of HD2Codeplug::ZoneElement
 * ********************************************************************************************* */
HD2Codeplug::ZoneElement::ZoneElement(uint8_t *ptr, size_t size)
  : Element(ptr, size)
{
  // pass...
}

HD2Codeplug::ZoneElement::ZoneElement(uint8_t *ptr)
  : Element(ptr, 1024)  // Full block — zone layout is tentative.
{
  // pass...
}

bool
HD2Codeplug::ZoneElement::isValid() const {
  // Check that marker byte is 0xFF and name has at least one printable ASCII character.
  if (getUInt8(Offset::marker()) != 0xFF)
    return false;
  // Name must have at least one printable character (not 0x00 or 0xFF).
  bool hasPrintable = false;
  for (unsigned int i = 0; i < Limit::nameLength(); i++) {
    uint8_t c = getUInt8(Offset::name() + i);
    if (c >= 0x20 && c < 0x7F) {
      hasPrintable = true;
      break;
    }
  }
  return hasPrintable;
}

void
HD2Codeplug::ZoneElement::clear() {
  memset(_data, 0xFF, 1024);
}

QString
HD2Codeplug::ZoneElement::name() const {
  return readASCII(Offset::name(), Limit::nameLength(), 0x00);
}

void
HD2Codeplug::ZoneElement::setName(const QString &name) {
  writeASCII(Offset::name(), name, Limit::nameLength(), 0x00);
}

unsigned int
HD2Codeplug::ZoneElement::memberCount() const {
  unsigned int count = 0;
  for (unsigned int i = 0; i < Limit::maxMembers(); i++) {
    uint16_t val = getUInt16_le(Offset::members() + i * 2);
    if (val == 0xFFFF)
      break;
    count++;
  }
  return count;
}

uint16_t
HD2Codeplug::ZoneElement::member(unsigned int index) const {
  return getUInt16_le(Offset::members() + index * 2);
}

Zone *
HD2Codeplug::ZoneElement::toZoneObj(Context &ctx, const ErrorStack &err) const {
  Q_UNUSED(ctx);
  Q_UNUSED(err);

  Zone *zone = new Zone(name());
  return zone;
}

bool
HD2Codeplug::ZoneElement::linkZoneObj(Zone *zone, Context &ctx, const ErrorStack &err) const {
  unsigned int count = memberCount();
  for (unsigned int i = 0; i < count; i++) {
    uint16_t chIdx = member(i);
    if (ctx.has<Channel>(chIdx)) {
      zone->A()->add(ctx.get<Channel>(chIdx));
    } else {
      logWarn() << "Zone '" << zone->name() << "' references unknown channel index "
                << chIdx << ".";
    }
  }
  Q_UNUSED(err);
  return true;
}


/* ********************************************************************************************* *
 * Implementation of HD2Codeplug::RxGroupAliasElement
 * ********************************************************************************************* */
HD2Codeplug::RxGroupAliasElement::RxGroupAliasElement(uint8_t *ptr, size_t size)
  : Element(ptr, size)
{
  // pass...
}

HD2Codeplug::RxGroupAliasElement::RxGroupAliasElement(uint8_t *ptr)
  : Element(ptr, RxGroupAliasElement::size())
{
  // pass...
}

bool
HD2Codeplug::RxGroupAliasElement::isValid() const {
  // Check name has at least one non-null, non-0xFF character.
  for (unsigned int i = 0; i < Limit::nameLength(); i++) {
    uint8_t c = getUInt8(Offset::name() + i);
    if (c != 0x00 && c != 0xFF)
      return true;
  }
  return false;
}

void
HD2Codeplug::RxGroupAliasElement::clear() {
  memset(_data, 0xFF, RxGroupAliasElement::size());
}

QString
HD2Codeplug::RxGroupAliasElement::name() const {
  return readASCII(Offset::name(), Limit::nameLength(), 0x00);
}

unsigned int
HD2Codeplug::RxGroupAliasElement::memberCount() const {
  unsigned int count = 0;
  for (unsigned int i = 0; i < Limit::maxMembers(); i++) {
    uint32_t id = getUInt32_le(Offset::members() + i * 4);
    if (id == 0xFFFFFFFF)
      break;
    count++;
  }
  return count;
}

uint32_t
HD2Codeplug::RxGroupAliasElement::member(unsigned int index) const {
  return getUInt32_le(Offset::members() + index * 4);
}


/* ********************************************************************************************* *
 * Implementation of HD2Codeplug::SettingsElement
 * ********************************************************************************************* */
HD2Codeplug::SettingsElement::SettingsElement(uint8_t *ptr, size_t size)
  : Element(ptr, size)
{
  // pass...
}

HD2Codeplug::SettingsElement::SettingsElement(uint8_t *ptr)
  : Element(ptr, 0x3280)  // full settings region
{
  // pass...
}

unsigned int
HD2Codeplug::SettingsElement::squelch() const {
  return getUInt8(Offset::squelch());
}

void
HD2Codeplug::SettingsElement::setSquelch(unsigned int level) {
  setUInt8(Offset::squelch(), level & 0xFF);
}

bool
HD2Codeplug::SettingsElement::voicePrompts() const {
  return getUInt8(Offset::flags2971()) & 0x20;
}

bool
HD2Codeplug::SettingsElement::rogerBeep() const {
  return getUInt8(Offset::flags2971()) & 0x02;
}

unsigned int
HD2Codeplug::SettingsElement::backlightTimeout() const {
  return getUInt8(Offset::backlight());
}

bool
HD2Codeplug::SettingsElement::keyBeep() const {
  return getUInt8(Offset::flags2977()) & 0x80;
}

int
HD2Codeplug::SettingsElement::micGain() const {
  return static_cast<int8_t>(getUInt8(Offset::micGain()));
}

void
HD2Codeplug::SettingsElement::setMicGain(int gain) {
  setUInt8(Offset::micGain(), static_cast<uint8_t>(static_cast<int8_t>(gain)));
}

unsigned int
HD2Codeplug::SettingsElement::brightness() const {
  return getUInt8(Offset::brightness()) + 1;  // 0-indexed in binary
}

bool
HD2Codeplug::SettingsElement::decode(Config *config, const ErrorStack &err) const {
  Q_UNUSED(err);

  // Map squelch (0-9 in radio).
  config->settings()->setSquelch(
      Level::fromValue(squelch(), {0, 9}));

  // Map mic gain (signed int8, -10 to +10 → map to 1-10 level).
  int mg = micGain();
  unsigned int micLevelVal = std::max(0, std::min(10, (mg + 10) / 2));
  config->settings()->setMicLevel(
      Level::fromValue(micLevelVal, {1, 10}));

  // Speech/voice prompts.
  config->settings()->enableSpeech(voicePrompts());

  // HD2-specific settings extension.
  HD2SettingsExtension *ext = new HD2SettingsExtension();
  ext->setPowerOnPasswordEnabled((getUInt8(Offset::flags2977()) & 0x08) != 0);
  ext->setRadioFunctionsEnabled((getUInt8(Offset::flags2979()) & 0x01) != 0);
  ext->setFmWorkModeVFO((getUInt8(Offset::flags2973()) & 0x04) != 0);
  ext->setFmWorkChannel(getUInt8(Offset::fmWorkCh()));
  ext->setRadioDW((getUInt8(Offset::flags2973()) & 0x10) != 0);
  config->settings()->setHD2Extension(ext);

  return true;
}

bool
HD2Codeplug::SettingsElement::encode(Config *config, const ErrorStack &err) {
  Q_UNUSED(err);

  // Encode generic settings.
  setSquelch(config->settings()->squelch().mapTo({0, 9}));
  int mg = config->settings()->micLevel().mapTo({1, 10}) * 2 - 10;
  setMicGain(mg);

  // Encode HD2-specific settings.
  HD2SettingsExtension *ext = config->settings()->hd2Extension();
  if (ext) {
    uint8_t f77 = getUInt8(Offset::flags2977());
    if (ext->powerOnPasswordEnabled()) f77 |= 0x08; else f77 &= ~0x08;
    setUInt8(Offset::flags2977(), f77);

    uint8_t f79 = getUInt8(Offset::flags2979());
    if (ext->radioFunctionsEnabled()) f79 |= 0x01; else f79 &= ~0x01;
    setUInt8(Offset::flags2979(), f79);

    uint8_t f73 = getUInt8(Offset::flags2973());
    if (ext->fmWorkModeVFO()) f73 |= 0x04; else f73 &= ~0x04;
    if (ext->radioDW()) f73 |= 0x10; else f73 &= ~0x10;
    setUInt8(Offset::flags2973(), f73);

    setUInt8(Offset::fmWorkCh(), ext->fmWorkChannel());
  }

  return true;
}


/* ********************************************************************************************* *
 * Implementation of HD2Codeplug::RadioIDElement
 * ********************************************************************************************* */
HD2Codeplug::RadioIDElement::RadioIDElement(uint8_t *ptr, size_t size)
  : Element(ptr, size)
{
  // pass...
}

HD2Codeplug::RadioIDElement::RadioIDElement(uint8_t *ptr)
  : Element(ptr, RadioIDElement::size())
{
  // pass...
}

bool
HD2Codeplug::RadioIDElement::isValid() const {
  uint32_t id = getUInt32_le(Offset::dmrId());
  return (id != 0) && (id != 0xFFFFFFFF);
}

void
HD2Codeplug::RadioIDElement::clear() {
  memset(_data, 0x00, RadioIDElement::size());
}

uint32_t
HD2Codeplug::RadioIDElement::dmrId() const {
  return getUInt32_le(Offset::dmrId());
}

void
HD2Codeplug::RadioIDElement::setDmrId(uint32_t id) {
  setUInt32_le(Offset::dmrId(), id);
}

QString
HD2Codeplug::RadioIDElement::name() const {
  return readASCII(Offset::name(), Limit::nameLength(), 0x00);
}

void
HD2Codeplug::RadioIDElement::setName(const QString &name) {
  writeASCII(Offset::name(), name, Limit::nameLength(), 0x00);
}


/* ********************************************************************************************* *
 * Implementation of HD2Codeplug
 * ********************************************************************************************* */
HD2Codeplug::HD2Codeplug(QObject *parent)
  : Codeplug(parent)
{
  addImage("Ailunce HD2 Codeplug");
  image(0).addElement(0, Offset::totalSize());
}

bool
HD2Codeplug::index(Config *config, Context &ctx, const ErrorStack &err) const {
  Q_UNUSED(err);

  // Map radio IDs.
  for (int i = 0; i < config->radioIDs()->count(); i++) {
    if (config->radioIDs()->get(i)->is<DMRRadioID>())
      ctx.add(config->radioIDs()->get(i)->as<DMRRadioID>(), i);
  }

  // Map contacts.
  for (int i = 0, d = 0; i < config->contacts()->count(); i++) {
    if (config->contacts()->contact(i)->is<DMRContact>()) {
      ctx.add(config->contacts()->contact(i)->as<DMRContact>(), d);
      d++;
    }
  }

  // Map RX group lists.
  for (int i = 0; i < config->rxGroupLists()->count(); i++)
    ctx.add(config->rxGroupLists()->list(i), i);

  // Map channels.
  for (int i = 0; i < config->channelList()->count(); i++)
    ctx.add(config->channelList()->channel(i), i);

  // Map zones.
  for (int i = 0; i < config->zones()->count(); i++)
    ctx.add(config->zones()->zone(i), i);

  return true;
}

Config *
HD2Codeplug::preprocess(Config *config, const ErrorStack &err) const {
  Config *copy = Codeplug::preprocess(config, err);
  if (nullptr == copy) {
    errMsg(err) << "Cannot pre-process HD2 codeplug.";
    return nullptr;
  }
  return copy;
}

bool
HD2Codeplug::encode(Config *config, const Flags &flags, const ErrorStack &err) {
  Q_UNUSED(flags);

  Context ctx(config);
  if (! index(config, ctx, err)) {
    errMsg(err) << "Cannot index configuration.";
    return false;
  }

  if (! encodeElements(ctx, err)) {
    errMsg(err) << "Cannot encode codeplug elements.";
    return false;
  }

  return true;
}

bool
HD2Codeplug::decode(Config *config, const ErrorStack &err) {
  Context ctx(config);

  if (! decodeElements(ctx, err)) {
    errMsg(err) << "Cannot decode codeplug elements.";
    return false;
  }

  if (! linkElements(ctx, err)) {
    errMsg(err) << "Cannot link codeplug elements.";
    return false;
  }

  return true;
}

bool
HD2Codeplug::decodeElements(Context &ctx, const ErrorStack &err) {
  // Decode radio IDs from table_4000 region.
  if (! decodeRadioIDs(ctx, err)) {
    errMsg(err) << "Cannot decode radio IDs.";
    return false;
  }

  // Decode contacts first (channels reference them by DMR ID).
  if (! decodeContacts(ctx, err)) {
    errMsg(err) << "Cannot decode contacts.";
    return false;
  }

  // Decode channels.
  if (! decodeChannels(ctx, err)) {
    errMsg(err) << "Cannot decode channels.";
    return false;
  }

  // Decode zones.
  if (! decodeZones(ctx, err)) {
    errMsg(err) << "Cannot decode zones.";
    return false;
  }

  // Apply RX Group Alias names to deduplicated Rx Lists.
  if (! applyRxGroupAliasNames(ctx, err)) {
    logWarn() << "Cannot apply RX group alias names (non-fatal).";
  }

  // Decode radio-wide settings.
  if (! decodeSettings(ctx, err)) {
    errMsg(err) << "Cannot decode settings.";
    return false;
  }

  return true;
}

bool
HD2Codeplug::linkElements(Context &ctx, const ErrorStack &err) {
  if (! linkChannels(ctx, err)) {
    errMsg(err) << "Cannot link channels.";
    return false;
  }

  if (! linkZones(ctx, err)) {
    errMsg(err) << "Cannot link zones.";
    return false;
  }

  return true;
}

bool
HD2Codeplug::encodeElements(Context &ctx, const ErrorStack &err) {
  if (! encodeContacts(ctx, err)) {
    errMsg(err) << "Cannot encode contacts.";
    return false;
  }

  if (! encodeChannels(ctx, err)) {
    errMsg(err) << "Cannot encode channels.";
    return false;
  }

  if (! encodeRadioIDs(ctx, err)) {
    errMsg(err) << "Cannot encode radio IDs.";
    return false;
  }

  // TODO: Settings encode disabled — investigating kill state.
  // The read-modify-write preserves all settings from the read phase.
  // {
  //   SettingsElement settings(data(Offset::settings()));
  //   if (! settings.encode(ctx.config(), err)) {
  //     errMsg(err) << "Cannot encode settings.";
  //     return false;
  //   }
  // }

  // TODO: Bitmap rebuild disabled — investigating kill state.
  // rebuildChannelBitmap();

  return true;
}


/* ********************************************************************************************* *
 * Contact decode/encode
 * ********************************************************************************************* */
bool
HD2Codeplug::decodeContacts(Context &ctx, const ErrorStack &err) {
  unsigned int offset = Offset::channels();  // contacts are at start of channels region

  for (unsigned int block = 0; block < contactBlockCount(); block++) {
    uint8_t *blockPtr = data(offset + block * 1024);
    for (unsigned int slot = 0; slot < 14; slot++) {
      ContactElement ce(blockPtr + slot * ContactElement::size());
      if (! ce.isValid())
        continue;

      DMRContact *contact = ce.toContactObj(ctx, err);
      if (nullptr == contact) {
        errMsg(err) << "Cannot decode contact at block " << block << " slot " << slot << ".";
        return false;
      }
      ctx.config()->contacts()->add(contact);
      ctx.add(contact, ctx.config()->contacts()->count() - 1);
    }
  }

  logDebug() << "Decoded " << ctx.config()->contacts()->count() << " contacts.";
  return true;
}

bool
HD2Codeplug::encodeContacts(Context &ctx, const ErrorStack &err) {
  Q_UNUSED(err);

  unsigned int offset = Offset::channels();
  unsigned int contactIdx = 0;

  for (unsigned int block = 0; block < contactBlockCount(); block++) {
    uint8_t *blockPtr = data(offset + block * 1024);
    // Clear the block first.
    memset(blockPtr, 0x00, 1024);
    for (unsigned int slot = 0; slot < 14; slot++) {
      if (contactIdx >= (unsigned int)ctx.config()->contacts()->count())
        return true;

      DMRContact *contact = ctx.config()->contacts()->get(contactIdx)->as<DMRContact>();
      if (! contact) {
        contactIdx++;
        continue;
      }

      ContactElement ce(blockPtr + slot * ContactElement::size());
      ce.encode(contact, ctx, err);
      contactIdx++;
    }
  }

  return true;
}


/* ********************************************************************************************* *
 * Channel decode/encode
 * ********************************************************************************************* */
bool
HD2Codeplug::decodeChannels(Context &ctx, const ErrorStack &err) {
  unsigned int offset = Offset::channels() + channelBlocksOffset();

  unsigned int channelIndex = 0;
  for (unsigned int block = 0; block < channelBlockCount(); block++) {
    uint8_t *blockPtr = data(offset + block * 1024);
    // Channels start at block offset 0x80, stride 176, 5 per block.
    for (unsigned int slot = 0; slot < 5; slot++) {
      ChannelElement ch(blockPtr + 0x80 + slot * ChannelElement::size());
      if (! ch.isValid())
        continue;

      Channel *obj = ch.toChannelObj(ctx, err);
      if (nullptr == obj) {
        errMsg(err) << "Cannot decode channel at block " << block << " slot " << slot << ".";
        return false;
      }

      ctx.add(obj, channelIndex);
      ctx.config()->channelList()->add(obj);
      channelIndex++;
    }
  }

  logDebug() << "Decoded " << channelIndex << " channels.";
  return true;
}

bool
HD2Codeplug::linkChannels(Context &ctx, const ErrorStack &err) {
  unsigned int offset = Offset::channels() + channelBlocksOffset();

  unsigned int channelIndex = 0;
  for (unsigned int block = 0; block < channelBlockCount(); block++) {
    uint8_t *blockPtr = data(offset + block * 1024);
    for (unsigned int slot = 0; slot < 5; slot++) {
      ChannelElement ch(blockPtr + 0x80 + slot * ChannelElement::size());
      if (! ch.isValid())
        continue;

      if (! ctx.has<Channel>(channelIndex)) {
        channelIndex++;
        continue;
      }

      Channel *obj = ctx.get<Channel>(channelIndex);
      if (! ch.linkChannelObj(obj, ctx, err)) {
        errMsg(err) << "Cannot link channel at index " << channelIndex << ".";
        return false;
      }
      channelIndex++;
    }
  }

  return true;
}

void
HD2Codeplug::rebuildChannelBitmap() {
  // The dual bitmap at vfo_config image offset 0x0200:
  //   bm1 = 0x0200..0x0376 (375 bytes)
  //   bm2 = 0x0377..0x04ED (375 bytes, must equal bm1)
  // Bit clear = channel slot populated, bit set = empty.
  // 375 * 8 = 3000 max channels.

  static constexpr unsigned int BM1_OFFSET = Offset::vfoConfig() + 0x0000;  // file 0x0200
  static constexpr unsigned int BM2_OFFSET = Offset::vfoConfig() + 0x0177;  // file 0x0377
  static constexpr unsigned int BM_SIZE = 375;

  // Start with all bits set (all empty).
  memset(data(BM1_OFFSET), 0xFF, BM_SIZE);

  // Scan channel blocks and clear bits for populated slots.
  unsigned int chOffset = Offset::channels() + channelBlocksOffset();
  for (unsigned int block = 0; block < channelBlockCount(); block++) {
    uint8_t *blockPtr = data(chOffset + block * 1024);
    for (unsigned int slot = 0; slot < 5; slot++) {
      unsigned int chIdx = block * 5 + slot;
      if (chIdx >= 3000)
        break;

      ChannelElement ch(blockPtr + 0x80 + slot * ChannelElement::size());
      if (ch.isValid()) {
        // Clear the bit (mark as populated).
        unsigned int byteIdx = chIdx / 8;
        unsigned int bitIdx = chIdx % 8;
        if (byteIdx < BM_SIZE)
          data(BM1_OFFSET)[byteIdx] &= ~(1 << bitIdx);
      }
    }
  }

  // Copy bm1 to bm2 (must be identical to avoid kill state).
  memcpy(data(BM2_OFFSET), data(BM1_OFFSET), BM_SIZE);

  logDebug() << "HD2: Rebuilt channel bitmap. bm1[0..4]="
             << QByteArray(reinterpret_cast<const char*>(data(BM1_OFFSET)), 5).toHex();
}

bool
HD2Codeplug::encodeChannels(Context &ctx, const ErrorStack &err) {
  unsigned int offset = Offset::channels() + channelBlocksOffset();
  unsigned int numChannels = ctx.config()->channelList()->count();

  unsigned int channelIdx = 0;
  for (unsigned int block = 0; block < channelBlockCount(); block++) {
    uint8_t *blockPtr = data(offset + block * 1024);
    for (unsigned int slot = 0; slot < 5; slot++) {
      ChannelElement ch(blockPtr + 0x80 + slot * ChannelElement::size());
      if (channelIdx < numChannels) {
        // Encode this channel.
        Channel *obj = ctx.config()->channelList()->channel(channelIdx);
        ch.encode(obj, ctx, err);
      }
      // Don't clear unused slots — the read-modify-write preserves original data.
      // The bitmap rebuild will correctly mark slots as populated or empty based
      // on their actual content (isValid check).
      channelIdx++;
    }
  }

  logDebug() << "HD2: Encoded " << numChannels << " channels, cleared "
             << (channelIdx - numChannels) << " unused slots.";
  return true;
}


/* ********************************************************************************************* *
 * Zone decode/link
 * ********************************************************************************************* */
bool
HD2Codeplug::decodeZones(Context &ctx, const ErrorStack &err) {
  unsigned int offset = Offset::zones();

  for (unsigned int block = 0; block < 12; block++) {
    uint8_t *blockPtr = data(offset + block * 1024);
    // Zone data starts at block offset 0x80 (tentative).
    ZoneElement ze(blockPtr + 0x80);
    if (! ze.isValid())
      continue;

    Zone *zone = ze.toZoneObj(ctx, err);
    if (nullptr == zone) {
      errMsg(err) << "Cannot decode zone at block " << block << ".";
      return false;
    }

    ctx.config()->zones()->add(zone);
    ctx.add(zone, block);
  }

  logDebug() << "Decoded " << ctx.config()->zones()->count() << " zones.";
  return true;
}

bool
HD2Codeplug::linkZones(Context &ctx, const ErrorStack &err) {
  unsigned int offset = Offset::zones();

  unsigned int zoneIdx = 0;
  for (unsigned int block = 0; block < 12; block++) {
    uint8_t *blockPtr = data(offset + block * 1024);
    ZoneElement ze(blockPtr + 0x80);
    if (! ze.isValid())
      continue;

    if (! ctx.has<Zone>(block))
      continue;

    Zone *zone = ctx.get<Zone>(block);
    if (! ze.linkZoneObj(zone, ctx, err)) {
      errMsg(err) << "Cannot link zone at block " << block << ".";
      return false;
    }
    zoneIdx++;
  }

  return true;
}


/* ********************************************************************************************* *
 * Radio ID decode/encode (table_4000 region)
 * ********************************************************************************************* */
bool
HD2Codeplug::decodeRadioIDs(Context &ctx, const ErrorStack &err) {
  Q_UNUSED(err);

  unsigned int offset = Offset::radioIDs();

  for (unsigned int i = 0; i < RadioIDElement::Limit::maxRadioIDs(); i++) {
    RadioIDElement rid(data(offset + i * RadioIDElement::size()));
    if (! rid.isValid())
      continue;

    QString name = rid.name();
    if (name.isEmpty())
      name = QString("Radio ID %1").arg(i + 1);

    DMRRadioID *radioId = new DMRRadioID(name, rid.dmrId());
    ctx.config()->radioIDs()->add(radioId);
    ctx.add(radioId, i);

    // Set the first radio ID as default.
    if (ctx.config()->radioIDs()->count() == 1)
      ctx.config()->settings()->setDefaultId(radioId);
  }

  // Also read DMR IDs from header (as fallback if table_4000 is empty).
  if (ctx.config()->radioIDs()->count() == 0) {
    for (unsigned int i = 0; i < 2; i++) {
      uint32_t id = qFromLittleEndian<uint32_t>(data(Offset::header() + i * 4));
      if (id != 0 && id != 0xFFFFFFFF) {
        DMRRadioID *radioId = new DMRRadioID(QString("Radio ID %1").arg(i + 1), id);
        ctx.config()->radioIDs()->add(radioId);
        ctx.add(radioId, i);
        if (ctx.config()->radioIDs()->count() == 1)
          ctx.config()->settings()->setDefaultId(radioId);
      }
    }
  }

  logDebug() << "Decoded " << ctx.config()->radioIDs()->count() << " radio IDs.";
  return true;
}

bool
HD2Codeplug::encodeRadioIDs(Context &ctx, const ErrorStack &err) {
  Q_UNUSED(err);

  unsigned int offset = Offset::radioIDs();

  // Clear the table_4000 block.
  memset(data(offset), 0x00, 1024);

  unsigned int count = std::min(
      (unsigned int)ctx.config()->radioIDs()->count(),
      RadioIDElement::Limit::maxRadioIDs());

  for (unsigned int i = 0; i < count; i++) {
    DMRRadioID *rid = ctx.config()->radioIDs()->get(i)->as<DMRRadioID>();
    if (! rid)
      continue;

    RadioIDElement el(data(offset + i * RadioIDElement::size()));
    el.setDmrId(rid->number());
    el.setName(rid->name());
  }

  // Also write first two IDs to header for compatibility.
  for (unsigned int i = 0; i < 2 && i < count; i++) {
    DMRRadioID *rid = ctx.config()->radioIDs()->get(i)->as<DMRRadioID>();
    if (rid)
      qToLittleEndian(rid->number(), data(Offset::header() + i * 4));
  }

  return true;
}


/* ********************************************************************************************* *
 * Settings decode
 * ********************************************************************************************* */
bool
HD2Codeplug::decodeSettings(Context &ctx, const ErrorStack &err) {
  SettingsElement settings(data(Offset::settings()));
  return settings.decode(ctx.config(), err);
}


/* ********************************************************************************************* *
 * RX Group Alias name application
 *
 * After channels are decoded, the inline Rx Lists have been deduplicated into
 * unnamed RXGroupList objects. The RX Group Alias table contains named lists
 * with the same DMR ID member sets. Match them up and apply the names.
 * ********************************************************************************************* */
bool
HD2Codeplug::applyRxGroupAliasNames(Context &ctx, const ErrorStack &err) {
  Q_UNUSED(err);

  unsigned int offset = Offset::rxGroupAlias();
  unsigned int numRecords = 0x14000 / RxGroupAliasElement::size();  // ~576 records in 80 blocks

  for (unsigned int i = 0; i < numRecords; i++) {
    RxGroupAliasElement alias(data(offset + i * RxGroupAliasElement::size()));
    if (! alias.isValid())
      continue;

    QString aliasName = alias.name();
    unsigned int aliasMemberCount = alias.memberCount();
    if (aliasName.isEmpty() || aliasMemberCount == 0)
      continue;

    // Collect member DMR IDs from the alias.
    QList<uint32_t> aliasIds;
    for (unsigned int m = 0; m < aliasMemberCount; m++)
      aliasIds.append(alias.member(m));

    // Search for a matching RXGroupList in the config.
    for (int g = 0; g < ctx.config()->rxGroupLists()->count(); g++) {
      RXGroupList *grp = ctx.config()->rxGroupLists()->list(g);
      if (grp->count() != (int)aliasMemberCount)
        continue;

      // Check if all members match (same order).
      bool match = true;
      for (int c = 0; c < grp->count(); c++) {
        DMRContact *contact = grp->contact(c);
        if (!contact || contact->number() != aliasIds[c]) {
          match = false;
          break;
        }
      }

      if (match) {
        grp->setName(aliasName);
        break;
      }
    }
  }

  return true;
}
