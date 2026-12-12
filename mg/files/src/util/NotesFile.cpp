#include "NotesFile.h"

#include <GfxRenderer.h>
#include <HalStorage.h>

#include <algorithm>
#include <cstdint>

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

}  // namespace

bool readNotes(std::string& out) { return readCapped(kNotesPath, kMaxNotesBytes, out); }

bool readSyncUrl(std::string& out) {
  std::string raw;
  if (!readCapped(kNotesUrlPath, 1024, raw)) return false;
  out = trim(raw.substr(0, raw.find('\n')));
  return out.rfind("http://", 0) == 0 || out.rfind("https://", 0) == 0;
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

}  // namespace notesfile
