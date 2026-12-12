#pragma once
#include <string>
#include <vector>

class GfxRenderer;

// Personal notes shown in the Notes screen and on the Notes sleep screen.
// /notes.txt holds the text. /notes-url.txt, when present, holds on its first
// line an http(s) address that /notes.txt is downloaded from, and on its
// optional second line the timer-wake refresh interval in minutes while the
// device sleeps (default 10, 0 turns the timer off).
namespace notesfile {

constexpr const char* kNotesPath = "/notes.txt";
constexpr const char* kNotesUrlPath = "/notes-url.txt";
// Bounds the text held in RAM; longer files are cut at this size.
constexpr size_t kMaxNotesBytes = 8192;
constexpr int kDefaultRefreshMinutes = 10;

// Reads /notes.txt. Returns false when the file is missing or empty.
bool readNotes(std::string& out);

// Reads the sync address. Returns false when none is set.
bool readSyncUrl(std::string& out);

// Sleep refresh interval from the second line of /notes-url.txt.
int readRefreshMinutes();

// Downloads url into /notes.txt (needs a live connection). `changed` reports
// whether the text differs from the previous copy. A failed download keeps the
// previous file.
bool syncFromUrl(const std::string& url, bool& changed);

// Splits on line breaks and word-wraps each line to maxWidth. An empty source
// line becomes an empty entry so paragraphs keep their spacing.
std::vector<std::string> layoutLines(const GfxRenderer& renderer, int fontId, const std::string& text, int maxWidth);

// Draws the Notes sleep screen into the frame buffer (no panel refresh).
// Returns false, drawing nothing, when there are no notes.
bool drawSleepScreen(GfxRenderer& renderer);

}  // namespace notesfile
