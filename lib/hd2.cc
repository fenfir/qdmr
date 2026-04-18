#include "hd2.hh"
#include "hd2_interface.hh"
#include "logger.hh"
#include <QThread>


RadioLimits * HD2::_limits = nullptr;

HD2::HD2(HD2Interface *device, QObject *parent)
  : Radio(parent), _device(device), _name("Ailunce HD2"), _config(nullptr)
{
  if ((nullptr==_device) || (! _device->isOpen())) {
    _task = StatusError;
    return;
  }
}

RadioInfo
HD2::defaultRadioInfo() {
  return RadioInfo(RadioInfo::HD2, "hd2",
                   "HD2", "Ailunce",
                   {HD2Interface::interfaceInfo()});
}


const QString &
HD2::name() const {
  return _name;
}

const Codeplug &
HD2::codeplug() const {
  return _codeplug;
}

Codeplug &
HD2::codeplug() {
  return _codeplug;
}

const RadioLimits &
HD2::limits() const {
  if (nullptr == _limits)
    _limits = new HD2Limits();
  return *_limits;
}

bool
HD2::startDownload(const TransferFlags &flags, const ErrorStack &err) {
  if (StatusIdle != _task)
    return false;

  _task = StatusDownload;
  _errorStack = err;

  if (flags.blocking()) {
    run();
    return (StatusIdle == _task);
  }

  if (_device && _device->isOpen())
    _device->moveToThread(this);

  start();
  return true;
}

bool
HD2::startUpload(Config *config, const Codeplug::Flags &flags, const ErrorStack &err) {
  if (StatusIdle != _task)
    return false;

  if (! (_config = config))
    return false;
  _codeplugFlags = flags;

  _task = StatusUpload;
  _errorStack = err;

  if (flags.blocking()) {
    run();
    return (StatusIdle == _task);
  }

  if (_device && _device->isOpen())
    _device->moveToThread(this);
  start();
  return true;
}

bool
HD2::startUploadCallsignDB(UserDatabase *db, const CallsignDB::Flags &selection, const ErrorStack &err) {
  Q_UNUSED(db); Q_UNUSED(selection);
  errMsg(err) << "The Ailunce HD2 does not support a call-sign DB.";
  return false;
}


bool
HD2::startUploadSatelliteConfig(SatelliteDatabase *db, const TransferFlags &flags, const ErrorStack &err) {
  Q_UNUSED(db); Q_UNUSED(flags);
  errMsg(err) << "Satellite config is not supported by the Ailunce HD2.";
  return false;
}


void
HD2::run() {
  if (StatusDownload == _task) {
    if ((nullptr==_device) || (! _device->isOpen())) {
      emit downloadError(this);
      return;
    }

    emit downloadStarted();

    if (! download()) {
      _device->read_finish();
      _device->reboot();
      _device->close();
      _task = StatusError;
      emit downloadError(this);
      return;
    }

    _task = StatusIdle;
    _device->reboot();
    _device->close();
    emit downloadFinished(this, &codeplug());
  } else if (StatusUpload == _task) {
    if ((nullptr==_device) || (! _device->isOpen())) {
      emit uploadError(this);
      return;
    }

    emit uploadStarted();

    if (! upload()) {
      _device->write_finish();
      _device->reboot();
      _device->close();
      _task = StatusError;
      emit uploadError(this);
      return;
    }

    _device->write_finish();
    _device->reboot();
    _device->close();
    _task = StatusIdle;

    emit uploadComplete(this);
  }
}

bool
HD2::download() {
  if (! _device->readCodeplug(_codeplug, [this](unsigned int n, unsigned int total){
                              emit downloadProgress(float(n*100)/total); }, _errorStack)) {
    errMsg(_errorStack) << "Cannot read codeplug from device.";
    return false;
  }

  return true;
}

bool
HD2::upload() {
  // Read-modify-write: read the full codeplug first to preserve unknown fields.
  if (! _device->readCodeplug(_codeplug, [this](unsigned int n, unsigned int total) {
                              emit uploadProgress(float(n*50)/total); }, _errorStack))
  {
    errMsg(_errorStack) << "Cannot read codeplug.";
    return false;
  }

  // The CPS does read + write in the same session (no END between).
  // But the radio needs a new handshake (SLC7000 + GetVer + probe) before writes.
  // For now, reconnect to start a clean write session.
  if (! _device->reconnect(_errorStack)) {
    errMsg(_errorStack) << "Cannot reconnect after read.";
    return false;
  }

  // The CPS sends SLC7000 + probe + ReadVFO before each write session.
  // TODO: implement the write handshake. For now, the reconnect + getVersion
  // in reconnect() should suffice since getVersion sends GetVer which is
  // equivalent to the initial handshake.

  // Encode config into codeplug.
  _codeplug.encode(_config, _codeplugFlags);

  // Write codeplug back to the device.
  if (! _device->writeCodeplug(_codeplug, [this](unsigned int n, unsigned int total) {
                               emit uploadProgress(50+float(n*50)/total); }, _errorStack)) {
    errMsg(_errorStack) << "Cannot write codeplug to the device.";
    return false;
  }

  // Send WriteCommit with IARU band limits (16 bytes at image offset 0).
  // The band limits are stored at the start of the codeplug image (header region).
  if (! _device->writeBandLimits(_codeplug.data(HD2Codeplug::Offset::bandLimits()), _errorStack)) {
    logWarn() << "HD2: Failed to write band limits (non-fatal).";
    // Non-fatal: the radio will keep its existing band limits.
  }

  return true;
}
