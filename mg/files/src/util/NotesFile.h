#pragma once
#include <cstdint>
#include <string>
#include <vector>

class GfxRenderer;

// Personal notes shown in the Notes screen and on the Notes sleep screen.
// /notes.txt holds the text. /notes-url.txt, when present, holds:
//   line 1: http(s) address that /notes.txt is downloaded from
//   line 2: timer-wake refresh interval in minutes while asleep (default 10, 0 = off)
//   line 3: optional http(s) address of a BMP sleep picture; "<address>.ver"
//           returns a short version string, and the picture is downloaded only
//           when that string changes.
// The Notes sleep screen shows the picture first; a short power-button press
// while asleep switches between picture and notes (see main.cpp).
namespace notesfile {

constexpr const char* kNotesPath = "/notes.txt";
constexpr const char* kNotesUrlPath = "/notes-url.txt";
// Bounds the text held in RAM; longer files are cut at this size.
constexpr size_t kMaxNotesBytes = 8192;
constexpr const char* kImagePath = "/notes-image.bmp";
constexpr const char* kImageVersionPath = "/notes-image.ver";
constexpr int kDefaultRefreshMinutes = 10;

enum class SleepView : uint8_t { Picture = 0, Notes = 1 };

// Which of the two Notes sleep screens is showing. Kept in RTC memory, so it
// survives deep sleep and timer wakes.
SleepView sleepView();
void setSleepView(SleepView view);

// Set while a timer or button wake redraws the sleep screen, so the sleep
// screen skips its "entering sleep" popup.
extern bool quietRedraw;

// Whether any sleep picture exists: the downloaded one, /sleep.bmp, or the
// /sleep folder.
bool hasPicture();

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

// Records a successful sync now (shown as "Son güncelleme" on the sleep screen).
void markSynced();

// Picture address from the third line of /notes-url.txt.
bool readImageUrl(std::string& out);

// Downloads the picture when its version string changed (needs a live
// connection). `changed` reports a new picture on disk.
bool syncImage(const std::string& url, bool& changed);

// Splits on line breaks and word-wraps each line to maxWidth. An empty source
// line becomes an empty entry so paragraphs keep their spacing.
std::vector<std::string> layoutLines(const GfxRenderer& renderer, int fontId, const std::string& text, int maxWidth);

// Draws the Notes sleep screen into the frame buffer (no panel refresh).
// Returns false, drawing nothing, when there are no notes.
bool drawSleepScreen(GfxRenderer& renderer);

}  // namespace notesfile
