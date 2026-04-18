#include "hd2_extension.hh"

HD2ChannelExtension::HD2ChannelExtension(QObject *parent)
  : ConfigExtension(parent),
    _gpsEnabled(false), _txGPS(false), _rxGPSInfo(false),
    _promiscuous(false), _rxAllColorCodes(false), _rxAllPrivateCalls(false),
    _encryptionType(0), _encryptionKeyIndex(0),
    _workAlone(false), _talkaround(false), _relay(false),
    _scanAdd(true), _fixedKeyDecrypt(false), _pttId(0),
    _killCodeIndex(0), _wakeUpCodeIndex(0), _txAuthorityAnalog(0),
    _gpsTimingReport(0), _dtmfCodeIndex(0)
{
  // pass...
}

ConfigItem *
HD2ChannelExtension::clone() const {
  HD2ChannelExtension *ext = new HD2ChannelExtension();
  if (! ext->copy(*this)) {
    ext->deleteLater();
    return nullptr;
  }
  return ext;
}

bool HD2ChannelExtension::gpsEnabled() const { return _gpsEnabled; }
void HD2ChannelExtension::enableGPS(bool enable) { _gpsEnabled = enable; }

bool HD2ChannelExtension::txGPS() const { return _txGPS; }
void HD2ChannelExtension::enableTxGPS(bool enable) { _txGPS = enable; }

bool HD2ChannelExtension::rxGPSInfo() const { return _rxGPSInfo; }
void HD2ChannelExtension::enableRxGPSInfo(bool enable) { _rxGPSInfo = enable; }

bool HD2ChannelExtension::promiscuous() const { return _promiscuous; }
void HD2ChannelExtension::enablePromiscuous(bool enable) { _promiscuous = enable; }

bool HD2ChannelExtension::rxAllColorCodes() const { return _rxAllColorCodes; }
void HD2ChannelExtension::enableRxAllColorCodes(bool enable) { _rxAllColorCodes = enable; }

bool HD2ChannelExtension::rxAllPrivateCalls() const { return _rxAllPrivateCalls; }
void HD2ChannelExtension::enableRxAllPrivateCalls(bool enable) { _rxAllPrivateCalls = enable; }

unsigned int HD2ChannelExtension::encryptionType() const { return _encryptionType; }
void HD2ChannelExtension::setEncryptionType(unsigned int type) { _encryptionType = type; }

unsigned int HD2ChannelExtension::encryptionKeyIndex() const { return _encryptionKeyIndex; }
void HD2ChannelExtension::setEncryptionKeyIndex(unsigned int index) { _encryptionKeyIndex = index; }

bool HD2ChannelExtension::workAlone() const { return _workAlone; }
void HD2ChannelExtension::setWorkAlone(bool on) { _workAlone = on; }

bool HD2ChannelExtension::talkaround() const { return _talkaround; }
void HD2ChannelExtension::setTalkaround(bool on) { _talkaround = on; }

bool HD2ChannelExtension::relay() const { return _relay; }
void HD2ChannelExtension::setRelay(bool on) { _relay = on; }

bool HD2ChannelExtension::scanAdd() const { return _scanAdd; }
void HD2ChannelExtension::setScanAdd(bool on) { _scanAdd = on; }

bool HD2ChannelExtension::fixedKeyDecrypt() const { return _fixedKeyDecrypt; }
void HD2ChannelExtension::setFixedKeyDecrypt(bool on) { _fixedKeyDecrypt = on; }

unsigned int HD2ChannelExtension::pttId() const { return _pttId; }
void HD2ChannelExtension::setPttId(unsigned int mode) { _pttId = mode; }

unsigned int HD2ChannelExtension::killCodeIndex() const { return _killCodeIndex; }
void HD2ChannelExtension::setKillCodeIndex(unsigned int index) { _killCodeIndex = index; }

unsigned int HD2ChannelExtension::wakeUpCodeIndex() const { return _wakeUpCodeIndex; }
void HD2ChannelExtension::setWakeUpCodeIndex(unsigned int index) { _wakeUpCodeIndex = index; }

unsigned int HD2ChannelExtension::txAuthorityAnalog() const { return _txAuthorityAnalog; }
void HD2ChannelExtension::setTxAuthorityAnalog(unsigned int auth) { _txAuthorityAnalog = auth; }

unsigned int HD2ChannelExtension::gpsTimingReport() const { return _gpsTimingReport; }
void HD2ChannelExtension::setGpsTimingReport(unsigned int seconds) { _gpsTimingReport = seconds; }

unsigned int HD2ChannelExtension::dtmfCodeIndex() const { return _dtmfCodeIndex; }
void HD2ChannelExtension::setDtmfCodeIndex(unsigned int index) { _dtmfCodeIndex = index; }


/* ********************************************************************************************* *
 * Implementation of HD2SettingsExtension
 * ********************************************************************************************* */
HD2SettingsExtension::HD2SettingsExtension(QObject *parent)
  : ConfigExtension(parent),
    _powerOnPasswordEnabled(false), _radioFunctionsEnabled(true),
    _fmWorkModeVFO(true), _fmWorkChannel(0), _radioDW(true)
{
}

ConfigItem *
HD2SettingsExtension::clone() const {
  HD2SettingsExtension *ext = new HD2SettingsExtension();
  if (! ext->copy(*this)) {
    ext->deleteLater();
    return nullptr;
  }
  return ext;
}

bool HD2SettingsExtension::powerOnPasswordEnabled() const { return _powerOnPasswordEnabled; }
void HD2SettingsExtension::setPowerOnPasswordEnabled(bool on) { _powerOnPasswordEnabled = on; }

bool HD2SettingsExtension::radioFunctionsEnabled() const { return _radioFunctionsEnabled; }
void HD2SettingsExtension::setRadioFunctionsEnabled(bool on) { _radioFunctionsEnabled = on; }

bool HD2SettingsExtension::fmWorkModeVFO() const { return _fmWorkModeVFO; }
void HD2SettingsExtension::setFmWorkModeVFO(bool vfo) { _fmWorkModeVFO = vfo; }

unsigned int HD2SettingsExtension::fmWorkChannel() const { return _fmWorkChannel; }
void HD2SettingsExtension::setFmWorkChannel(unsigned int ch) { _fmWorkChannel = ch; }

bool HD2SettingsExtension::radioDW() const { return _radioDW; }
void HD2SettingsExtension::setRadioDW(bool on) { _radioDW = on; }
