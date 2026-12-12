#!/usr/bin/env python3
"""Applies the MG notes changes to a CrossPoint checkout (run from the repo root).

New files are copied from mg/files/; existing files get exact text replacements.
Each replacement must match exactly once, so an upstream change fails loudly.
"""
import pathlib
import shutil
import sys

ROOT = pathlib.Path(".")
FILES = pathlib.Path(__file__).resolve().parent / "files"

EDITS = [
    ("src/CrossPointSettings.h", "    COVER_TRANSPARENT = 8,\n    SLEEP_SCREEN_MODE_COUNT",
     "    COVER_TRANSPARENT = 8,\n    NOTES = 9,  // /notes.txt drawn as the sleep screen\n    SLEEP_SCREEN_MODE_COUNT"),
    ("src/CrossPointSettings.h", "  uint8_t sleepScreen = DARK;", "  uint8_t sleepScreen = NOTES;"),
    ("src/CrossPointSettings.h", "  uint8_t refreshFrequency = REFRESH_15;", "  uint8_t refreshFrequency = REFRESH_10;"),
    ("src/SettingsList.cpp",
     "    values[CrossPointSettings::COVER_TRANSPARENT] = StrId::STR_COVER_TRANSPARENT;\n",
     "    values[CrossPointSettings::COVER_TRANSPARENT] = StrId::STR_COVER_TRANSPARENT;\n"
     "    values[CrossPointSettings::NOTES] = StrId::STR_MY_NOTES;\n"),
    ("src/activities/ActivityManager.h",
     "enum class HomeMenuItem { NONE, FILE_BROWSER, LIBRARY, PLUGINS, OPDS_BROWSER, FILE_TRANSFER, SETTINGS_MENU };",
     "enum class HomeMenuItem { NONE, FILE_BROWSER, LIBRARY, PLUGINS, OPDS_BROWSER, FILE_TRANSFER, NOTES, SETTINGS_MENU };"),
    ("src/activities/ActivityManager.h", "  void goToLibrary();\n", "  void goToLibrary();\n  void goToNotes();\n"),
    ("src/activities/ActivityManager.cpp", '#include "home/HomeActivity.h"\n',
     '#include "home/HomeActivity.h"\n#include "home/NotesActivity.h"\n'),
    ("src/activities/ActivityManager.cpp", "void ActivityManager::goToLibrary() {",
     "void ActivityManager::goToNotes() {\n"
     "  auto activity = makeUniqueNoThrow<NotesActivity>(renderer, mappedInput);\n"
     "  if (!activity) {\n"
     '    LOG_ERR("ACT", "OOM: notes activity");\n'
     "    return;\n"
     "  }\n"
     "  replaceActivity(std::move(activity));\n"
     "}\n\n"
     "void ActivityManager::goToLibrary() {"),
    ("src/activities/boot_sleep/SleepActivity.h", "  void renderBlankSleepScreen() const;\n",
     "  void renderBlankSleepScreen() const;\n  void renderNotesSleepScreen() const;\n"),
    ("src/activities/boot_sleep/SleepActivity.cpp", '#include "images/MoonIcon.h"\n',
     '#include "images/MoonIcon.h"\n#include "util/NotesFile.h"\n'),
    ("src/activities/boot_sleep/SleepActivity.cpp",
     "    case (CrossPointSettings::SLEEP_SCREEN_MODE::BLANK):\n      return renderBlankSleepScreen();\n",
     "    case (CrossPointSettings::SLEEP_SCREEN_MODE::BLANK):\n      return renderBlankSleepScreen();\n"
     "    case (CrossPointSettings::SLEEP_SCREEN_MODE::NOTES):\n      return renderNotesSleepScreen();\n"),
    ("src/activities/boot_sleep/SleepActivity.cpp", "void SleepActivity::renderBlankSleepScreen() const {",
     """void SleepActivity::renderNotesSleepScreen() const {
  std::string text;
  if (!notesfile::readNotes(text)) return renderDefaultSleepScreen();

  const auto& metrics = UITheme::getInstance().getMetrics();
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  const int x = metrics.contentSidePadding;
  const int contentWidth = pageWidth - 2 * x;
  const int titleHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);

  renderer.clearScreen();
  int y = metrics.topPadding + metrics.verticalSpacing;
  renderer.drawText(UI_12_FONT_ID, x, y, tr(STR_MY_NOTES), true, EpdFontFamily::BOLD);
  y += titleHeight + metrics.verticalSpacing / 2;
  renderer.drawLine(x, y, pageWidth - x, y, 2, true);
  y += metrics.verticalSpacing;

  const auto lines = notesfile::layoutLines(renderer, UI_10_FONT_ID, text, contentWidth);
  const int bottom = pageHeight - metrics.verticalSpacing;
  for (const auto& line : lines) {
    if (y + lineHeight > bottom) break;
    if (!line.empty()) renderer.drawText(UI_10_FONT_ID, x, y, line.c_str());
    y += lineHeight;
  }
  renderer.displayBuffer(kSleepClean);
}

void SleepActivity::renderBlankSleepScreen() const {"""),
    ("src/activities/home/HomeActivity.h", "  static int menuItemToIndex(HomeMenuItem item, HomeMenuItem slot) {",
     "  static int menuItemToIndex(HomeMenuItem item, HomeMenuItem slot, bool notes) {"),
    ("src/activities/home/HomeActivity.h",
     "    if (item == HomeMenuItem::FILE_TRANSFER || item == HomeMenuItem::OPDS_BROWSER) return i;\n"
     "    ++i;\n"
     "    if (item == HomeMenuItem::SETTINGS_MENU) return i;",
     "    if (item == HomeMenuItem::FILE_TRANSFER || item == HomeMenuItem::OPDS_BROWSER) return i;\n"
     "    ++i;\n"
     "    if (notes) {\n"
     "      if (item == HomeMenuItem::NOTES) return i;\n"
     "      ++i;\n"
     "    }\n"
     "    if (item == HomeMenuItem::SETTINGS_MENU) return i;"),
    ("src/activities/home/HomeActivity.h", "  static HomeMenuItem indexToMenuItem(int idx, HomeMenuItem slot) {",
     "  static HomeMenuItem indexToMenuItem(int idx, HomeMenuItem slot, bool notes) {"),
    ("src/activities/home/HomeActivity.h",
     "    if (idx == i++) return HomeMenuItem::FILE_TRANSFER;\n    if (idx == i) return HomeMenuItem::SETTINGS_MENU;",
     "    if (idx == i++) return HomeMenuItem::FILE_TRANSFER;\n"
     "    if (notes && idx == i++) return HomeMenuItem::NOTES;\n"
     "    if (idx == i) return HomeMenuItem::SETTINGS_MENU;"),
    ("src/activities/home/HomeActivity.h", "  void onPluginsOpen();\n",
     "  void onPluginsOpen();\n"
     "  // The cover grid draws a fixed tab set, so Notes lives in the list home only.\n"
     "  bool showsNotes() const { return !coverGridUi; }\n"),
    ("src/activities/home/HomeActivity.cpp",
     "  if (slotItem() != HomeMenuItem::NONE) {\n    count++;\n  }\n  return count;",
     "  if (slotItem() != HomeMenuItem::NONE) {\n    count++;\n  }\n  if (showsNotes()) count++;\n  return count;"),
    ("src/activities/home/HomeActivity.cpp", "menuItemToIndex(initialMenuItem, slotItem())",
     "menuItemToIndex(initialMenuItem, slotItem(), showsNotes())"),
    ("src/activities/home/HomeActivity.cpp", "switch (indexToMenuItem(menuIndex, slotItem())) {",
     "switch (indexToMenuItem(menuIndex, slotItem(), showsNotes())) {"),
    ("src/activities/home/HomeActivity.cpp",
     "      case HomeMenuItem::FILE_TRANSFER:\n        onFileTransferOpen();\n        break;\n",
     "      case HomeMenuItem::FILE_TRANSFER:\n        onFileTransferOpen();\n        break;\n"
     "      case HomeMenuItem::NOTES:\n        activityManager.goToNotes();\n        break;\n"),
    ("src/activities/home/HomeActivity.cpp",
     "tr(STR_FILE_TRANSFER),\n                                        tr(STR_SETTINGS_TITLE)};\n"
     "  std::vector<UIIcon> menuIcons = {Folder, Library, Transfer, Settings};",
     "tr(STR_FILE_TRANSFER), tr(STR_MY_NOTES),\n                                        tr(STR_SETTINGS_TITLE)};\n"
     "  std::vector<UIIcon> menuIcons = {Folder, Library, Transfer, Text, Settings};"),
]

STRINGS = {
    "english": [
        ("STR_MY_NOTES", "My Notes"),
        ("STR_NOTES_EMPTY", "No notes yet. Put notes.txt on the SD card or set a sync URL in notes-url.txt."),
        ("STR_NOTES_SYNCING", "Updating notes..."),
        ("STR_NOTES_SYNC_FAILED", "Could not update notes. Showing the saved copy."),
        ("STR_NOTES_UPDATE", "Update"),
    ],
    "turkish": [
        ("STR_MY_NOTES", "Notlarım"),
        ("STR_NOTES_EMPTY", "Henüz not yok. SD karta notes.txt koyun ya da notes-url.txt içine bir adres yazın."),
        ("STR_NOTES_SYNCING", "Notlar güncelleniyor..."),
        ("STR_NOTES_SYNC_FAILED", "Notlar güncellenemedi. Kayıtlı kopya gösteriliyor."),
        ("STR_NOTES_UPDATE", "Güncelle"),
    ],
}


def main() -> int:
    for src in FILES.rglob("*"):
        if src.is_file():
            dest = ROOT / src.relative_to(FILES)
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(src, dest)
            print(f"added {dest}")

    for path, old, new in EDITS:
        p = ROOT / path
        text = p.read_text(encoding="utf-8")
        count = text.count(old)
        if count != 1:
            print(f"ERROR: {path}: expected 1 match, found {count}:\n{old}", file=sys.stderr)
            return 1
        p.write_text(text.replace(old, new), encoding="utf-8")
        print(f"edited {path}")

    for lang, entries in STRINGS.items():
        p = ROOT / "lib/I18n/translations" / f"{lang}.yaml"
        text = p.read_text(encoding="utf-8")
        if not text.endswith("\n"):
            text += "\n"
        for key, value in entries:
            if f"\n{key}:" in text:
                print(f"ERROR: {lang}: {key} already exists", file=sys.stderr)
                return 1
            text += f'{key}: "{value}"\n'
        p.write_text(text, encoding="utf-8")
        print(f"strings added to {lang}.yaml")
    return 0


if __name__ == "__main__":
    sys.exit(main())
