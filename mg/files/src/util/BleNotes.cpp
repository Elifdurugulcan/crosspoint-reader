#include "BleNotes.h"

#if defined(FREEINK_CAP_BLE_HID_HOST) && FREEINK_CAP_BLE_HID_HOST

#include <HalStorage.h>
#include <Logging.h>
#include <NimBLEDevice.h>
#include <TrustedTime.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>

#include "NotesFile.h"

namespace blenotes {

namespace {

constexpr uint32_t kScanMs = 3000;            // phone advertises every ~250 ms
constexpr uint32_t kConnectTimeoutMs = 5000;  // NimBLE 2.x: milliseconds
constexpr uint16_t kPreferredMtu = 247;
constexpr size_t kMaxPictureBytes = 400 * 1024;
constexpr const char* kNotesTmp = "/notes.ble.tmp";
constexpr const char* kImageTmp = "/notes-image.ble.tmp";

// Remembers the first advertiser of our service and ends the scan early.
class FindPhone : public NimBLEScanCallbacks {
 public:
  bool found = false;
  NimBLEAddress address;
  void onResult(const NimBLEAdvertisedDevice* dev) override {
    if (found || !dev->isAdvertisingService(NimBLEUUID(kServiceUuid))) return;
    found = true;
    address = dev->getAddress();
    NimBLEDevice::getScan()->stop();
  }
};

std::string infoValue(const std::string& info, const char* key) {
  const std::string k = std::string(key) + "=";
  size_t pos = 0;
  while (pos < info.size()) {
    const size_t end = info.find('\n', pos);
    const std::string line = info.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
    if (line.rfind(k, 0) == 0) {
      std::string v = line.substr(k.size());
      while (!v.empty() && (v.back() == '\r' || v.back() == ' ')) v.pop_back();
      return v;
    }
    if (end == std::string::npos) break;
    pos = end + 1;
  }
  return {};
}

// Streams `length` bytes of item `type` ('N' or 'I') into `path`.
bool fetchItem(NimBLERemoteCharacteristic* ctrl, NimBLERemoteCharacteristic* data, const char type,
               const size_t length, const char* path) {
  const uint8_t select[5] = {static_cast<uint8_t>(type), 0, 0, 0, 0};
  if (!ctrl->writeValue(select, sizeof(select), true)) {
    LOG_INF("BLEN", "Select %c failed", type);
    return false;
  }
  HalFile out;
  if (!Storage.openFileForWrite("NOTES", path, out)) return false;
  size_t received = 0;
  bool ok = true;
  while (received < length) {
    const NimBLEAttValue chunk = data->readValue();
    if (chunk.size() == 0) {
      ok = false;
      break;
    }
    const size_t take = std::min(static_cast<size_t>(chunk.size()), length - received);
    if (out.write(chunk.data(), take) != take) {
      ok = false;
      break;
    }
    received += take;
  }
  out.close();
  if (!ok) {
    LOG_INF("BLEN", "Item %c stopped at %u of %u bytes", type, static_cast<unsigned>(received),
            static_cast<unsigned>(length));
    Storage.remove(path);
  }
  return ok;
}

// Replaces `target` with the downloaded temporary file.
bool commit(const char* tmp, const char* target) {
  if (Storage.exists(target) && !Storage.remove(target)) return false;
  return Storage.rename(tmp, target);
}

bool readFileString(const char* path, std::string& out) {
  out.clear();
  return Storage.readFileToString("NOTES", path, 1024, out);
}

bool talkToPhone(NimBLEClient* client, bool& notesChanged, bool& pictureChanged) {
  NimBLERemoteService* svc = client->getService(NimBLEUUID(kServiceUuid));
  if (!svc) return false;
  NimBLERemoteCharacteristic* infoChr = svc->getCharacteristic(NimBLEUUID(kInfoUuid));
  NimBLERemoteCharacteristic* ctrl = svc->getCharacteristic(NimBLEUUID(kCtrlUuid));
  NimBLERemoteCharacteristic* data = svc->getCharacteristic(NimBLEUUID(kDataUuid));
  if (!infoChr || !ctrl || !data) return false;

  const NimBLEAttValue infoRaw = infoChr->readValue();
  const std::string info(infoRaw.c_str(), infoRaw.size());
  LOG_INF("BLEN", "Phone info: %s", info.c_str());

  const int64_t phoneTime = std::strtoll(infoValue(info, "t").c_str(), nullptr, 10);
  if (phoneTime > 0) trustedtime::adopt(phoneTime);

  // Notes: always fetched (a few KB), compared with the copy on the card.
  const size_t notesLen = std::strtoul(infoValue(info, "n").c_str(), nullptr, 10);
  if (notesLen > 0 && notesLen <= notesfile::kMaxNotesBytes * 2) {
    std::string before;
    notesfile::readNotes(before);
    if (!fetchItem(ctrl, data, 'N', notesLen, kNotesTmp)) return false;
    if (!commit(kNotesTmp, notesfile::kNotesPath)) return false;
    std::string after;
    notesfile::readNotes(after);
    notesChanged = after != before;
  }
  notesfile::markSynced();

  // Picture: only when its version differs from the one on the card.
  const std::string version = infoValue(info, "i");
  const size_t pictureLen = std::strtoul(infoValue(info, "il").c_str(), nullptr, 10);
  if (!version.empty() && pictureLen > 0 && pictureLen <= kMaxPictureBytes) {
    std::string stored;
    readFileString(notesfile::kImageVersionPath, stored);
    while (!stored.empty() && (stored.back() == '\n' || stored.back() == '\r' || stored.back() == ' ')) {
      stored.pop_back();
    }
    if (stored != version || !Storage.exists(notesfile::kImagePath)) {
      if (fetchItem(ctrl, data, 'I', pictureLen, kImageTmp) && commit(kImageTmp, notesfile::kImagePath)) {
        HalFile out;
        if (Storage.openFileForWrite("NOTES", notesfile::kImageVersionPath, out)) {
          out.write(reinterpret_cast<const uint8_t*>(version.data()), version.size());
          out.close();
        }
        pictureChanged = true;
        LOG_INF("BLEN", "Picture updated to %s", version.c_str());
      }
    }
  }
  return true;
}

}  // namespace

bool syncFromPhone(bool& notesChanged, bool& pictureChanged) {
  notesChanged = false;
  pictureChanged = false;
  if (NimBLEDevice::isInitialized()) NimBLEDevice::deinit(true);
  if (!NimBLEDevice::init("X4")) {
    LOG_INF("BLEN", "NimBLE init failed");
    return false;
  }
  NimBLEDevice::setMTU(kPreferredMtu);

  FindPhone finder;
  NimBLEScan* scan = NimBLEDevice::getScan();
  scan->setScanCallbacks(&finder, false);
  scan->setActiveScan(false);
  scan->setInterval(100);
  scan->setWindow(100);
  scan->getResults(kScanMs, false);
  scan->setScanCallbacks(nullptr, false);
  scan->clearResults();

  bool answered = false;
  if (!finder.found) {
    LOG_INF("BLEN", "Phone not found");
  } else {
    NimBLEClient* client = NimBLEDevice::createClient();
    if (client) {
      client->setConnectTimeout(kConnectTimeoutMs);
      if (client->connect(finder.address, true, false, true)) {
        LOG_INF("BLEN", "Connected, MTU %u", client->getMTU());
        answered = talkToPhone(client, notesChanged, pictureChanged);
        client->disconnect();
      } else {
        LOG_INF("BLEN", "Connect failed");
      }
      NimBLEDevice::deleteClient(client);
    }
  }
  NimBLEDevice::deinit(true);
  LOG_INF("BLEN", "Phone sync %s, notes %s, picture %s", answered ? "ok" : "failed",
          notesChanged ? "changed" : "same", pictureChanged ? "changed" : "same");
  return answered;
}

}  // namespace blenotes

#else  // no Bluetooth host in this build

namespace blenotes {
bool syncFromPhone(bool& notesChanged, bool& pictureChanged) {
  notesChanged = false;
  pictureChanged = false;
  return false;
}
}  // namespace blenotes

#endif
