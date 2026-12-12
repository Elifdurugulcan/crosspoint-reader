#include "NotesActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <WiFi.h>

#include <algorithm>
#include <cstdio>

#include "SilentRestart.h"
#include "activities/network/WifiSelectionActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "network/HttpDownloader.h"
#include "network/WifiPowerSaveGuard.h"
#include "util/NotesFile.h"

void NotesActivity::onEnter() {
  Activity::onEnter();
  loadText();
  if (notesfile::readSyncUrl(syncUrl)) {
    startSync();
    return;
  }
  requestUpdate();
}

void NotesActivity::onExit() {
  Activity::onExit();
  // Like the other Wi-Fi screens: reboot into a clean heap instead of tearing
  // the stack down in place.
  if (wifiActivated) {
    WiFi.disconnect(false);
    delay(30);
    silentRestart();
  }
}

void NotesActivity::loadText() {
  if (!notesfile::readNotes(text)) text.clear();
  lines.clear();
  linesWidth = -1;
  page = 0;
}

void NotesActivity::startSync() {
  status = Status::SYNCING;
  wifiActivated = true;
  requestUpdateAndWait();
  if (WiFi.status() == WL_CONNECTED) {
    onWifiReady(true);
    return;
  }
  auto wifi = makeUniqueNoThrow<WifiSelectionActivity>(renderer, mappedInput);
  if (!wifi) {
    onWifiReady(false);
    return;
  }
  startActivityForResult(std::move(wifi), [this](const ActivityResult& result) { onWifiReady(!result.isCancelled); });
}

void NotesActivity::onWifiReady(const bool connected) {
  bool ok = false;
  if (connected) {
    // Modem sleep stalls short transfers into timeouts (see KOReaderSyncActivity).
    WiFi.setSleep(false);
    WifiPowerSaveGuard psGuard;
    ok = HttpDownloader::downloadToFile(syncUrl, notesfile::kNotesPath) == HttpDownloader::OK;
    LOG_DBG("NOTES", "Sync %s (HTTP %d)", ok ? "ok" : "failed", HttpDownloader::lastStatus());
  }
  status = ok ? Status::IDLE : Status::SYNC_FAILED;
  loadText();
  requestUpdate();
}

int NotesActivity::linesPerPage() const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int top = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  const int bottom = renderer.getScreenHeight() - metrics.buttonHintsHeight - metrics.verticalSpacing;
  return std::max(1, (bottom - top) / renderer.getLineHeight(UI_10_FONT_ID));
}

int NotesActivity::pageCount() const {
  const int per = linesPerPage();
  return std::max(1, (static_cast<int>(lines.size()) + per - 1) / per);
}

void NotesActivity::loop() {
  if (status == Status::SYNCING) return;

  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    onGoHome(HomeMenuItem::NOTES);
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm) && !syncUrl.empty()) {
    startSync();
    return;
  }
  const bool next = mappedInput.wasReleased(MappedInputManager::Button::Down) ||
                    mappedInput.wasReleased(MappedInputManager::Button::Right) ||
                    mappedInput.wasReleased(MappedInputManager::Button::PageForward);
  const bool prev = mappedInput.wasReleased(MappedInputManager::Button::Up) ||
                    mappedInput.wasReleased(MappedInputManager::Button::Left) ||
                    mappedInput.wasReleased(MappedInputManager::Button::PageBack);
  if (next && page + 1 < pageCount()) {
    ++page;
    requestUpdate();
  } else if (prev && page > 0) {
    --page;
    requestUpdate();
  }
}

void NotesActivity::render(RenderLock&&) {
  renderer.clearScreen();

  const auto& metrics = UITheme::getInstance().getMetrics();
  const int pageWidth = renderer.getScreenWidth();
  const int x = metrics.contentSidePadding;
  const int contentWidth = pageWidth - 2 * x;
  const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);

  if (linesWidth != contentWidth) {
    lines = notesfile::layoutLines(renderer, UI_10_FONT_ID, text, contentWidth);
    linesWidth = contentWidth;
    page = std::min(page, pageCount() - 1);
  }

  char subtitle[16] = "";
  if (pageCount() > 1) snprintf(subtitle, sizeof(subtitle), "%d/%d", page + 1, pageCount());
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, tr(STR_MY_NOTES),
                 subtitle[0] ? subtitle : nullptr);

  int y = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;

  const char* message = nullptr;
  if (status == Status::SYNCING) message = tr(STR_NOTES_SYNCING);
  if (status == Status::SYNC_FAILED) message = tr(STR_NOTES_SYNC_FAILED);
  if (message) {
    for (const auto& line : renderer.wrappedText(SMALL_FONT_ID, message, contentWidth, 2)) {
      renderer.drawText(SMALL_FONT_ID, x, y, line.c_str());
      y += renderer.getLineHeight(SMALL_FONT_ID);
    }
    y += metrics.verticalSpacing;
  }

  if (lines.empty()) {
    for (const auto& line : renderer.wrappedText(UI_10_FONT_ID, tr(STR_NOTES_EMPTY), contentWidth, 6)) {
      renderer.drawText(UI_10_FONT_ID, x, y, line.c_str());
      y += lineHeight;
    }
  } else {
    const int bottom = renderer.getScreenHeight() - metrics.buttonHintsHeight - metrics.verticalSpacing;
    const int per = linesPerPage();
    const int first = page * per;
    const int last = std::min(static_cast<int>(lines.size()), first + per);
    for (int i = first; i < last && y + lineHeight <= bottom; ++i) {
      if (!lines[i].empty()) renderer.drawText(UI_10_FONT_ID, x, y, lines[i].c_str());
      y += lineHeight;
    }
  }

  const auto labels =
      mappedInput.mapLabels(tr(STR_BACK), syncUrl.empty() ? "" : tr(STR_NOTES_UPDATE), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);

  renderer.displayBuffer();
}
