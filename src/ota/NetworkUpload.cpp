#include "ota/NetworkUpload.h"

#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <Update.h>

#include "ota/UpdatePassword.h"
#include "Log.h"
#include "Storage.h"

namespace {
    const char* errorName(const ota_error_t error) {
        switch (error) {
            case OTA_AUTH_ERROR: return "Wrong update password";
            case OTA_BEGIN_ERROR: return "Couldn't start writing";
            case OTA_CONNECT_ERROR: return "Couldn't connect back to the computer";
            case OTA_RECEIVE_ERROR: return "Upload interrupted";
            case OTA_END_ERROR: return "Image invalid";
            default: return "Update failed";
        }
    }
}

NetworkUpload::NetworkUpload(FirmwareUpdate& update) : _update(update) {}

void NetworkUpload::begin() {
    ArduinoOTA.setPort(Port);
    // mDNS is already running, the service is announced on it in start()
    ArduinoOTA.setMdnsEnabled(false);
    // The restart is left to loop(), which says so on the panel first
    ArduinoOTA.setRebootOnSuccess(false);

    ArduinoOTA.onStart([this] {
        const bool files = ArduinoOTA.getCommand() == U_SPIFFS;
        _succeeded = false;
        _error = nullptr;
        // Can't be refused: handle() made sure of that, and has kept others from starting since
        _attempt = _update.claim(UpdateSource::Network, Update.size(), files);
        _startLock.unlock();
        // Update has only been set up at this point, the first write comes after this returns
        if (files) Storage::closeForUpload();
        if (_onProgress) _onProgress();
    });
    ArduinoOTA.onProgress([this](const unsigned int written, unsigned int) {
        _update.progress(_attempt, written);
        if (_onProgress) _onProgress();
    });
    // These two only take note: ArduinoOTA still uses Update after some errors. See finishUpload()
    ArduinoOTA.onEnd([this] { _succeeded = true; });
    ArduinoOTA.onError([this](const ota_error_t error) {
        LOGF("Network upload: %s\n", errorName(error));
        if (!_error) _error = errorName(error);
    });

    if (UpdatePassword::isSet()) start();
}

void NetworkUpload::start() {
    ArduinoOTA.setPasswordHash(UpdatePassword::hash().c_str());
    ArduinoOTA.begin();
    // Lets PlatformIO and the Arduino IDE find the board, marked as needing a password
    MDNS.enableArduino(Port, true);
    _listening = true;
    LOGF("Network upload: listening on port %u\n", Port);
}

void NetworkUpload::passwordChanged() {
    if (_listening) {
        _restartNeeded = true;
    } else {
        _startRequested = true;
    }
}

void NetworkUpload::handle() {
    if (_startRequested.exchange(false)) start();
    if (!_listening) return;

    // ArduinoOTA writes with the same Update as the other sources and doesn't know about them, so it
    // only gets to run while none of them does. From here until onStart, none can start either
    _startLock = _update.holdStarts();
    if (_update.canStart()) ArduinoOTA.handle();
    if (_startLock.owns_lock()) _startLock.unlock();

    // A wrong password or a failure to begin is refused before onStart, and leaves nothing to finish
    if (_attempt != 0) finishUpload();
}

void NetworkUpload::finishUpload() {
    // After a files upload that succeeded, storage stays closed until the restart. Data is written in
    // blocks, so a little of it may have arrived without changing the flash yet
    if (!_succeeded && _update.replacesFiles()) Storage::reopenAfterFailedUpload(_update.written() > 0);
    _update.complete(_attempt, _succeeded, _error);
    _attempt = 0;
}

void NetworkUpload::onProgress(std::function<void()> callback) {
    _onProgress = std::move(callback);
}
