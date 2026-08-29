#ifndef PATHS_H
#define PATHS_H

#include <string>

// Resolves the directory assets/ actually lives in (trailing '/' included),
// so the binary works when launched from anywhere — double-clicked from
// Finder, Explorer, or a Start Menu shortcut — not just when the working
// directory happens to be the project root. See docs/REVIEW.md §3.4.
//
// Checks, in order: a macOS .app bundle's Contents/Resources/assets (when
// running from inside one), an assets/ folder next to the executable (the
// installed/packaged layout on Windows and Linux), then falls back to a
// plain "assets/" relative to the current working directory (so `cmake
// --build build --target run`, which runs from the project root, still
// works unchanged during development).
std::string getAssetsDir();

#endif
