#pragma once
#include <TFT_eSPI.h>

#include "version.h"

// Over-the-air updates from the GitHub repo's releases.
//
// The newest release (tag "v<N>") with a firmware.bin attached is checked
// against FW_VERSION (version.h). Updates are downloaded over HTTPS with the
// server certificate checked, written to the spare app slot, checked against
// GitHub's SHA-256 for the file, and booted. A new version that doesn't keep
// running for 2 minutes (or until the schedules load) is rolled back to the
// previous one by the bootloader.
//
// The repo is public, so no GitHub login is needed (unauthenticated API
// limit: 60 requests an hour per IP, far more than a nightly check uses).
namespace ota {

int version();  // FW_VERSION

// Call first thing in setup(). Logs the version and whether it's on trial.
void bootCheck();
// A new version is only confirmed (kept after a restart) once it has shown it
// can do everything it needs to fetch the next one: the dashboard loaded, an
// ESPN download worked, GitHub's releases answered, and 3 minutes have passed. Until then a restart
// (power cut, crash, watchdog) goes back to the previous version.
void appReady();   // the dashboard has loaded
bool onTrial();    // a new version is running that isn't confirmed yet
void networkOk();  // a download from ESPN worked (called by net.cpp)

struct Release {
  bool ok = false;       // the check worked
  String error;          // why not
  int version = 0;       // from the tag, "v7" -> 7
  String tag, notes;     // notes: the release description (shortened)
  String assetUrl;       // firmware.bin (GitHub API asset URL)
  String sha256;         // GitHub's checksum for it, hex (may be empty)
  size_t size = 0;
  bool newer() const { return ok && version > FW_VERSION; }
};

// Asks GitHub for the newest release.
Release latest();
// Downloads, checks and installs `r`, then restarts. Returns false (and
// keeps running the current version) if anything goes wrong; `error` says why.
bool install(TFT_eSPI& tft, const Release& r, String& error);

// Call from the main loop. Checks GitHub every hour overnight, soon after
// starting, and at least once a day; a newer version is
// installed at the first quiet moment (`quiet`: no game on or coming up soon)
// between 1 and 6 am local, or, if the nights stay busy, at the first quiet
// moment once it has waited a day.
// Returns true if it drew over the screen (an install that failed): redraw.
bool tick(TFT_eSPI& tft, bool quiet);

}  // namespace ota
