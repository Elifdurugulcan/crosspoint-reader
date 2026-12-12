#pragma once
#include <string>
#include <vector>

#include "activities/Activity.h"

// Shows /notes.txt page by page. When /notes-url.txt holds an address, the
// screen downloads a fresh copy over Wi-Fi on entry and on Confirm.
class NotesActivity final : public Activity {
  enum class Status { IDLE, SYNCING, SYNC_FAILED };

  std::string text;
  std::string syncUrl;
  std::vector<std::string> lines;  // laid out for the current screen width
  int linesWidth = -1;
  int page = 0;
  Status status = Status::IDLE;
  bool wifiActivated = false;

  void loadText();
  void startSync();
  void onWifiReady(bool connected);
  int linesPerPage() const;
  int pageCount() const;

 public:
  explicit NotesActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("Notes", renderer, mappedInput) {}
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
};
