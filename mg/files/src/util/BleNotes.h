#pragma once

// Notes and sleep picture over Bluetooth LE from the "X4 Köprü" phone app.
//
// The phone runs a GATT server and advertises kServiceUuid. On a timer wake
// the X4 scans briefly, connects, and reads:
//   INFO  (read)        text lines "key=value": n (notes length), i (picture
//                       version), il (picture length), t (phone clock, unix)
//   CTRL  (write, resp) 5 bytes: 'N' or 'I', then a little-endian uint32 offset
//   DATA  (read)        the next chunk of the selected item from the offset,
//                       shorter than the ATT MTU, advancing on every read
// The picture is a BMP the phone prepared for the panel (480x800, 2-bit).
namespace blenotes {

constexpr const char* kServiceUuid = "a4f50a29-b025-4218-959a-0960eaccc0c6";
constexpr const char* kInfoUuid = "e9e33533-8836-4a0b-9b9b-6bb186e06045";
constexpr const char* kCtrlUuid = "fbe9c288-8cd0-4a12-a779-0e900e91ea73";
constexpr const char* kDataUuid = "96d91e36-a7c6-4ad4-8209-d136476cf25a";

// Scans for the phone, fetches the notes and (when its version changed) the
// picture, and tears Bluetooth down again. Returns true when the phone
// answered, whether or not anything changed. Starts and stops NimBLE itself,
// so call it only while nothing else uses Bluetooth (the timer-wake path).
bool syncFromPhone(bool& notesChanged, bool& pictureChanged);

}  // namespace blenotes
