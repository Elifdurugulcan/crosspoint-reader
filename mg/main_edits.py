"""main.cpp edits for the MG notes sync: refresh on the way into sleep and on a timer wake."""

MAIN = "src/main.cpp"

MAIN_EDITS = [
    (MAIN, "#include <esp_heap_caps.h>\n",
     "#include <esp_heap_caps.h>\n#include <esp_sleep.h>\n#include <esp_system.h>\n"),
    (MAIN, '#include "fontIds.h"\n', '#include "fontIds.h"\n#include "util/NotesFile.h"\n'),
    (MAIN, "constexpr pluginevents::DrainLimits SLEEP_DRAIN_LIMITS{4, 15000};",
     """// MG notes: the Notes sleep screen downloads /notes.txt on the way into sleep
// and, while the device sleeps, on a timer wake (see refreshNotesOnTimerWake).
static bool notesSleepSyncEnabled(std::string& url) {
  return SETTINGS.sleepScreen == CrossPointSettings::SLEEP_SCREEN_MODE::NOTES && notesfile::readSyncUrl(url);
}

static void syncNotesForSleep(const bool allowNetwork) {
  std::string url;
  if (!allowNetwork || !notesSleepSyncEnabled(url)) return;
  if (!joinWifiForSleep(false)) return;
  bool changed = false;
  notesfile::syncFromUrl(url, changed);
}

// Arms the timer wake for the next notes refresh. Reads the SD card, so it
// runs before Storage.prepareForDeepSleep(). Off below 20% battery.
static void armNotesTimerWake() {
  std::string url;
  if (!notesSleepSyncEnabled(url)) return;
  const int minutes = notesfile::readRefreshMinutes();
  if (minutes <= 0) return;
  uint16_t battery = 0;
  if (powerManager.readBatteryPercentage(battery) && battery < 20) {
    LOG_INF("SLP", "Notes timer off: battery %u%%", battery);
    return;
  }
  esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(minutes) * 60ULL * 1000000ULL);
  LOG_INF("SLP", "Notes timer armed: %d min", minutes);
}

constexpr pluginevents::DrainLimits SLEEP_DRAIN_LIMITS{4, 15000};"""),
    (MAIN, "  APP_STATE.saveToFile();\n\n  activityManager.goToSleep(fromTimeout);",
     "  APP_STATE.saveToFile();\n\n  syncNotesForSleep(bluetoothStopped);\n\n  activityManager.goToSleep(fromTimeout);"),
    (MAIN,
     '  halTiltSensor.deepSleep();\n  display.deepSleep();\n  Storage.prepareForDeepSleep();\n'
     '  LOG_DBG("MAIN", "Entering deep sleep");',
     '  armNotesTimerWake();\n  halTiltSensor.deepSleep();\n  display.deepSleep();\n  Storage.prepareForDeepSleep();\n'
     '  LOG_DBG("MAIN", "Entering deep sleep");'),
    (MAIN, "void setup() {\n  BoardConfig::holdPowerRails();",
     """// Timer wake from a Notes sleep: download the notes, repaint the sleep screen
// only when they changed, and sleep again without showing any other screen.
// App state (open book, splash flag) is left as the last real sleep saved it.
static void refreshNotesOnTimerWake() {
  LOG_INF("MAIN", "Notes timer wake");
  std::string url;
  bool changed = false;
  if (notesSleepSyncEnabled(url) && joinWifiForSleep(false)) {
    notesfile::syncFromUrl(url, changed);
  }
  if (WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
  }
  bool displayUp = false;
  if (changed) {
    setupDisplayAndFonts(true);
    displayUp = true;
    if (notesfile::drawSleepScreen(renderer)) renderer.displayBuffer(HalDisplay::HALF_REFRESH);
  }
  armNotesTimerWake();
  halTiltSensor.deepSleep();
  if (displayUp) display.deepSleep();
  Storage.prepareForDeepSleep();
  powerManager.startDeepSleep(gpio);
}

void setup() {
  BoardConfig::holdPowerRails();"""),
    (MAIN, "  trustedtime::init();\n  bleturner::begin(pageturner::host, SETTINGS.ble);",
     "  trustedtime::init();\n"
     "  if (esp_reset_reason() == ESP_RST_DEEPSLEEP && esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER) {\n"
     "    refreshNotesOnTimerWake();\n"
     "  }\n"
     "  bleturner::begin(pageturner::host, SETTINGS.ble);"),
    (MAIN,
     '        LOG_DBG("MAIN", "Power-button wake not held for %lu ms, sleeping", WAKE_HOLD_MS);\n'
     "        Storage.prepareForDeepSleep();",
     '        LOG_DBG("MAIN", "Power-button wake not held for %lu ms, sleeping", WAKE_HOLD_MS);\n'
     "        armNotesTimerWake();\n"
     "        Storage.prepareForDeepSleep();"),
]
