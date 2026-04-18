/** @defgroup hd2 Ailunce HD2
 *
 * This module collects all classes implementing the codeplug and communication protocol
 * for the Ailunce HD2 DMR radio.
 *
 * The HD2 uses a CH340 USB-serial chip at 119200 baud with a custom framing protocol.
 * Protocol reverse-engineered from USB pcaps of the official Windows CPS. */
#ifndef HD2_HH
#define HD2_HH

#include "radio.hh"
#include "hd2_interface.hh"
#include "hd2_codeplug.hh"
#include "hd2_limits.hh"

/** Implements the Ailunce HD2 DMR radio.
 * @ingroup hd2 */
class HD2 : public Radio
{
  Q_OBJECT

public:
  /** Constructs a new instance representing an Ailunce HD2. */
  explicit HD2(HD2Interface *device=nullptr, QObject *parent=nullptr);

public:
  /** Returns the default radio info. */
  static RadioInfo defaultRadioInfo();

  const QString &name() const;

  const RadioLimits &limits() const;

  const Codeplug &codeplug() const;
  Codeplug &codeplug();

  bool startDownload(const TransferFlags &flags, const ErrorStack &err);
  bool startUpload(Config *config, const Codeplug::Flags &flags, const ErrorStack &err);
  bool startUploadCallsignDB(UserDatabase *db, const CallsignDB::Flags &selection, const ErrorStack &err);
  bool startUploadSatelliteConfig(SatelliteDatabase *db, const TransferFlags &flags, const ErrorStack &err);

protected:
  /** Thread main routine. */
  void run();

private:
  virtual bool download();
  virtual bool upload();

protected:
  /** Owns the interface to the device. */
  HD2Interface *_device;
  /** Holds the device name. */
  QString _name;
  /** The binary codeplug. */
  HD2Codeplug _codeplug;
  /** The generic configuration. */
  Config *_config;
  /** Codeplug flags. */
  Codeplug::Flags _codeplugFlags;

private:
  /** Singleton radio limits. */
  static RadioLimits *_limits;
};

#endif // HD2_HH
