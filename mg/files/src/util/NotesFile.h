#pragma once
#include <string>
#include <vector>

class GfxRenderer;

// Personal notes shown in the Notes screen and on the Notes sleep screen.
// /notes.txt holds the text; the first line of /notes-url.txt, when present,
// is an http(s) address the Notes screen downloads /notes.txt from.
namespace notesfile {

constexpr const char* kNotesPath = "/notes.txt";
constexpr const char* kNotesUrlPath = "/notes-url.txt";
// Bounds the text held in RAM; longer files are cut at this size.
constexpr size_t kMaxNotesBytes = 8192;

// Reads /notes.txt. Returns false when the file is missing or empty.
bool readNotes(std::string& out);

// Reads the sync address. Returns false when none is set.
bool readSyncUrl(std::string& out);

// Splits on line breaks and word-wraps each line to maxWidth. An empty source
// line becomes an empty entry so paragraphs keep their spacing.
std::vector<std::string> layoutLines(const GfxRenderer& renderer, int fontId, const std::string& text, int maxWidth);

}  // namespace notesfile
