#ifndef HD2EXTENSION_HH
#define HD2EXTENSION_HH

#include "configobject.hh"

/** Implements the HD2-specific channel extension for DMR channels.
 * These are settings the HD2 supports but QDMR's generic DMRChannel does not model.
 * @ingroup hd2 */
class HD2ChannelExtension : public ConfigExtension
{
  Q_OBJECT

  Q_PROPERTY(bool gpsEnabled READ gpsEnabled WRITE enableGPS)
  Q_PROPERTY(bool txGPS READ txGPS WRITE enableTxGPS)
  Q_PROPERTY(bool rxGPSInfo READ rxGPSInfo WRITE enableRxGPSInfo)
  Q_PROPERTY(bool promiscuous READ promiscuous WRITE enablePromiscuous)
  Q_PROPERTY(bool rxAllColorCodes READ rxAllColorCodes WRITE enableRxAllColorCodes)
  Q_PROPERTY(bool rxAllPrivateCalls READ rxAllPrivateCalls WRITE enableRxAllPrivateCalls)
  Q_PROPERTY(unsigned int encryptionType READ encryptionType WRITE setEncryptionType)
  Q_PROPERTY(unsigned int encryptionKeyIndex READ encryptionKeyIndex WRITE setEncryptionKeyIndex)
  Q_PROPERTY(bool workAlone READ workAlone WRITE setWorkAlone)
  Q_PROPERTY(bool talkaround READ talkaround WRITE setTalkaround)
  Q_PROPERTY(bool relay READ relay WRITE setRelay)
  Q_PROPERTY(bool scanAdd READ scanAdd WRITE setScanAdd)
  Q_PROPERTY(bool fixedKeyDecrypt READ fixedKeyDecrypt WRITE setFixedKeyDecrypt)
  Q_PROPERTY(unsigned int pttId READ pttId WRITE setPttId)
  Q_PROPERTY(unsigned int killCodeIndex READ killCodeIndex WRITE setKillCodeIndex)
  Q_PROPERTY(unsigned int wakeUpCodeIndex READ wakeUpCodeIndex WRITE setWakeUpCodeIndex)
  Q_PROPERTY(unsigned int txAuthorityAnalog READ txAuthorityAnalog WRITE setTxAuthorityAnalog)
  Q_PROPERTY(unsigned int gpsTimingReport READ gpsTimingReport WRITE setGpsTimingReport)
  Q_PROPERTY(unsigned int dtmfCodeIndex READ dtmfCodeIndex WRITE setDtmfCodeIndex)

public:
  Q_INVOKABLE explicit HD2ChannelExtension(QObject *parent=nullptr);

  ConfigItem *clone() const override;

  bool gpsEnabled() const;
  void enableGPS(bool enable);

  bool txGPS() const;
  void enableTxGPS(bool enable);

  bool rxGPSInfo() const;
  void enableRxGPSInfo(bool enable);

  bool promiscuous() const;
  void enablePromiscuous(bool enable);

  bool rxAllColorCodes() const;
  void enableRxAllColorCodes(bool enable);

  bool rxAllPrivateCalls() const;
  void enableRxAllPrivateCalls(bool enable);

  /** Returns the encryption type (0=Off, 1=Normal, 2=Enhanced, 3=ARC4, 4=AES128, 5=AES256). */
  unsigned int encryptionType() const;
  void setEncryptionType(unsigned int type);

  /** Returns the encryption key index (0-15). */
  unsigned int encryptionKeyIndex() const;
  void setEncryptionKeyIndex(unsigned int index);

  bool workAlone() const;
  void setWorkAlone(bool on);

  bool talkaround() const;
  void setTalkaround(bool on);

  bool relay() const;
  void setRelay(bool on);

  bool scanAdd() const;
  void setScanAdd(bool on);

  bool fixedKeyDecrypt() const;
  void setFixedKeyDecrypt(bool on);

  /** PTT ID mode: 0=None, 1=BOT, 2=EOT, 3=Both. */
  unsigned int pttId() const;
  void setPttId(unsigned int mode);

  /** Kill Code: 1-based priority contact index, 0=none. */
  unsigned int killCodeIndex() const;
  void setKillCodeIndex(unsigned int index);

  /** WakeUp Code: 1-based priority contact index, 0=none. */
  unsigned int wakeUpCodeIndex() const;
  void setWakeUpCodeIndex(unsigned int index);

  /** TX Authority (analog): 0=AllowTX, 1=ChannelFree, 3=ProhibitTX. */
  unsigned int txAuthorityAnalog() const;
  void setTxAuthorityAnalog(unsigned int auth);

  /** GPS Timing Report interval in seconds (0=OFF, 30-1000). */
  unsigned int gpsTimingReport() const;
  void setGpsTimingReport(unsigned int seconds);

  /** DTMF code index (0-based, 0-127). */
  unsigned int dtmfCodeIndex() const;
  void setDtmfCodeIndex(unsigned int index);

protected:
  bool _gpsEnabled;
  bool _txGPS;
  bool _rxGPSInfo;
  bool _promiscuous;
  bool _rxAllColorCodes;
  bool _rxAllPrivateCalls;
  unsigned int _encryptionType;
  unsigned int _encryptionKeyIndex;
  bool _workAlone;
  bool _talkaround;
  bool _relay;
  bool _scanAdd;
  bool _fixedKeyDecrypt;
  unsigned int _pttId;
  unsigned int _killCodeIndex;
  unsigned int _wakeUpCodeIndex;
  unsigned int _txAuthorityAnalog;
  unsigned int _gpsTimingReport;
  unsigned int _dtmfCodeIndex;
};


/** Implements the HD2-specific radio-wide settings extension.
 * These are settings the HD2 supports but QDMR's generic Settings class does not model.
 * @ingroup hd2 */
class HD2SettingsExtension : public ConfigExtension
{
  Q_OBJECT

  Q_PROPERTY(bool powerOnPasswordEnabled READ powerOnPasswordEnabled WRITE setPowerOnPasswordEnabled)
  Q_PROPERTY(bool radioFunctionsEnabled READ radioFunctionsEnabled WRITE setRadioFunctionsEnabled)
  Q_PROPERTY(bool fmWorkModeVFO READ fmWorkModeVFO WRITE setFmWorkModeVFO)
  Q_PROPERTY(unsigned int fmWorkChannel READ fmWorkChannel WRITE setFmWorkChannel)
  Q_PROPERTY(bool radioDW READ radioDW WRITE setRadioDW)

public:
  Q_INVOKABLE explicit HD2SettingsExtension(QObject *parent=nullptr);

  ConfigItem *clone() const override;

  /** Power On Password enable (0x2977 bit 3). */
  bool powerOnPasswordEnabled() const;
  void setPowerOnPasswordEnabled(bool on);

  /** Radio Functions enable (0x2979 bit 0). */
  bool radioFunctionsEnabled() const;
  void setRadioFunctionsEnabled(bool on);

  /** FM Radio Work Mode: true=VFO, false=CH (0x2973 bit 2). */
  bool fmWorkModeVFO() const;
  void setFmWorkModeVFO(bool vfo);

  /** FM Radio Work Channel (0-based, 0x297D). */
  unsigned int fmWorkChannel() const;
  void setFmWorkChannel(unsigned int ch);

  /** FM broadcast dual watch (0x2973 bit 4). */
  bool radioDW() const;
  void setRadioDW(bool on);

protected:
  bool _powerOnPasswordEnabled;
  bool _radioFunctionsEnabled;
  bool _fmWorkModeVFO;
  unsigned int _fmWorkChannel;
  bool _radioDW;
};

#endif // HD2EXTENSION_HH
