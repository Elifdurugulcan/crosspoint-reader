#include "NotesFile.h"

#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <esp_attr.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include "components/UITheme.h"
#include "fontIds.h"
#include "network/HttpDownloader.h"

namespace notesfile {

namespace {

// Reads at most `cap` bytes. Cutting a long file can split a UTF-8 sequence,
// so a trailing partial character is dropped.
bool readCapped(const char* path, size_t cap, std::string& out) {
  out.clear();
  HalFile file;
  if (!Storage.openFileForRead("NOTES", path, file)) return false;
  const size_t want = std::min(file.fileSize(), cap);
  if (want == 0) return false;
  out.resize(want);
  const int got = file.read(out.data(), want);
  if (got <= 0) {
    out.clear();
    return false;
  }
  out.resize(static_cast<size_t>(got));
  if (out.size() == cap) {
    size_t end = out.size();
    size_t lead = end;
    while (lead > 0 && (static_cast<uint8_t>(out[lead - 1]) & 0xC0) == 0x80) --lead;
    if (lead > 0) {
      const uint8_t c = static_cast<uint8_t>(out[lead - 1]);
      const size_t len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
      if (end - (lead - 1) < len) out.resize(lead - 1);
    }
  }
  // A UTF-8 byte order mark would render as a stray glyph.
  if (out.size() >= 3 && static_cast<uint8_t>(out[0]) == 0xEF && static_cast<uint8_t>(out[1]) == 0xBB &&
      static_cast<uint8_t>(out[2]) == 0xBF) {
    out.erase(0, 3);
  }
  return !out.empty();
}

std::string trim(const std::string& s) {
  const char* ws = " \t\r\n";
  const size_t b = s.find_first_not_of(ws);
  if (b == std::string::npos) return {};
  return s.substr(b, s.find_last_not_of(ws) - b + 1);
}

// Time of the last successful download. RTC memory survives deep sleep, so
// the timer-wake refreshes keep it; a cold boot forgets it.
RTC_DATA_ATTR time_t lastSyncTime = 0;
RTC_DATA_ATTR uint8_t currentView = 0;

// Line `index` (0-based) of /notes-url.txt, trimmed; empty when missing.
std::string urlFileLine(const size_t index) {
  std::string raw;
  if (!readCapped(kNotesUrlPath, 1024, raw)) return {};
  size_t start = 0;
  for (size_t i = 0; i < index; ++i) {
    const size_t nl = raw.find('\n', start);
    if (nl == std::string::npos) return {};
    start = nl + 1;
  }
  return trim(raw.substr(start, raw.find('\n', start) - start));
}

bool isHttpUrl(const std::string& s) { return s.rfind("http://", 0) == 0 || s.rfind("https://", 0) == 0; }

}  // namespace

bool readNotes(std::string& out) { return readCapped(kNotesPath, kMaxNotesBytes, out); }

bool quietRedraw = false;

SleepView sleepView() { return currentView == 1 ? SleepView::Notes : SleepView::Picture; }

void setSleepView(const SleepView view) { currentView = view == SleepView::Notes ? 1 : 0; }

bool hasPicture() { return Storage.exists(kImagePath) || Storage.exists("/sleep.bmp") || Storage.exists("/sleep"); }

bool readSyncUrl(std::string& out) {
  out = urlFileLine(0);
  return isHttpUrl(out);
}

bool readImageUrl(std::string& out) {
  out = urlFileLine(2);
  return isHttpUrl(out);
}

int readRefreshMinutes() {
  if (!Storage.exists(kNotesUrlPath)) return kDefaultRefreshMinutes;
  const std::string line = urlFileLine(1);
  if (line.empty()) return kDefaultRefreshMinutes;
  char* end = nullptr;
  const long minutes = std::strtol(line.c_str(), &end, 10);
  if (end == line.c_str() || minutes < 0) return kDefaultRefreshMinutes;
  // 0 turns the timer off; anything else is held to 5 minutes .. 24 hours.
  if (minutes == 0) return 0;
  return static_cast<int>(std::min(std::max(minutes, 5L), 24L * 60L));
}

void markSynced() { lastSyncTime = time(nullptr); }

bool syncFromUrl(const std::string& url, bool& changed) {
  changed = false;
  std::string before;
  readNotes(before);
  const auto result = HttpDownloader::downloadToFile(url, kNotesPath);
  if (result != HttpDownloader::OK) {
    LOG_INF("NOTES", "Sync failed (HTTP %d)", HttpDownloader::lastStatus());
    return false;
  }
  std::string after;
  readNotes(after);
  changed = after != before;
  lastSyncTime = time(nullptr);
  LOG_INF("NOTES", "Synced, %s", changed ? "changed" : "unchanged");
  return true;
}

bool syncImage(const std::string& url, bool& changed) {
  changed = false;
  std::string version;
  const bool gotVersion = HttpDownloader::fetchUrl(url + ".ver", [&version](const uint8_t* data, const size_t len) {
    version.append(reinterpret_cast<const char*>(data), len);
    return version.size() <= 128;  // a version string, not a body
  });
  version = trim(version);
  if (!gotVersion || version.empty() || version.size() > 128) {
    LOG_INF("NOTES", "Picture version unavailable (HTTP %d)", HttpDownloader::lastStatus());
    return false;
  }
  std::string stored;
  readCapped(kImageVersionPath, 256, stored);
  if (trim(stored) == version && Storage.exists(kImagePath)) return true;

  if (HttpDownloader::downloadToFile(url, kImagePath) != HttpDownloader::OK) {
    LOG_INF("NOTES", "Picture download failed (HTTP %d)", HttpDownloader::lastStatus());
    return false;
  }
  HalFile out;
  if (Storage.openFileForWrite("NOTES", kImageVersionPath, out)) {
    out.write(reinterpret_cast<const uint8_t*>(version.data()), version.size());
    out.close();
  }
  changed = true;
  LOG_INF("NOTES", "Picture updated to %s", version.c_str());
  return true;
}

std::vector<std::string> layoutLines(const GfxRenderer& renderer, const int fontId, const std::string& text,
                                     const int maxWidth) {
  std::vector<std::string> lines;
  size_t start = 0;
  while (start <= text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    std::string line = text.substr(start, end - start);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) {
      lines.emplace_back();
    } else {
      // A generous line cap: wrappedText only adds an ellipsis past it.
      for (auto& wrapped : renderer.wrappedText(fontId, line.c_str(), maxWidth, 64)) {
        lines.push_back(std::move(wrapped));
      }
    }
    if (end == text.size()) break;
    start = end + 1;
  }
  while (!lines.empty() && lines.back().empty()) lines.pop_back();
  return lines;
}

bool drawSleepScreen(GfxRenderer& renderer) {
  std::string text;
  if (!readNotes(text)) return false;

  const auto& metrics = UITheme::getInstance().getMetrics();
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  const int x = metrics.contentSidePadding;
  const int contentWidth = pageWidth - 2 * x;
  const int titleHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);
  const int footerHeight = renderer.getLineHeight(SMALL_FONT_ID);

  renderer.clearScreen();
  int y = metrics.topPadding + metrics.verticalSpacing;
  renderer.drawText(UI_12_FONT_ID, x, y, tr(STR_MY_NOTES), true, EpdFontFamily::BOLD);
  y += titleHeight + metrics.verticalSpacing / 2;
  renderer.drawLine(x, y, pageWidth - x, y, 2, true);
  y += metrics.verticalSpacing;

  // Footer: when the notes were last downloaded, if known since the last cold boot.
  int bottom = pageHeight - metrics.verticalSpacing;
  // A clock that never got set reads as 1970; such a stamp would only mislead.
  if (lastSyncTime > 1700000000) {
    struct tm local;
    localtime_r(&lastSyncTime, &local);
    char footer[64];
    snprintf(footer, sizeof(footer), "%s %02d.%02d %02d:%02d", tr(STR_NOTES_UPDATED), local.tm_mday, local.tm_mon + 1,
             local.tm_hour, local.tm_min);
    const int footerY = pageHeight - metrics.verticalSpacing - footerHeight;
    renderer.drawText(SMALL_FONT_ID, x, footerY, footer);
    bottom = footerY - metrics.verticalSpacing / 2;
  }

  for (const auto& line : layoutLines(renderer, UI_10_FONT_ID, text, contentWidth)) {
    if (y + lineHeight > bottom) break;
    if (!line.empty()) renderer.drawText(UI_10_FONT_ID, x, y, line.c_str());
    y += lineHeight;
  }
  return true;
}

}  // namespace notesfile
