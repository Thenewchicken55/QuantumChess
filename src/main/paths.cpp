#include "paths.h"
#include "raylib.h"

std::string getAssetsDir() {
    std::string base = GetApplicationDirectory(); // trailing '/' included

#ifdef __APPLE__
    // Running from inside a QuantumChess.app bundle: the executable sits at
    // Contents/MacOS/QuantumChess and assets are bundled at
    // Contents/Resources/assets.
    std::string bundleAssets = base + "../Resources/assets/";
    if (DirectoryExists(bundleAssets.c_str())) return bundleAssets;
#endif

    // Installed/packaged layout on Windows and Linux: assets/ sits right
    // next to the executable.
    std::string sideBySide = base + "assets/";
    if (DirectoryExists(sideBySide.c_str())) return sideBySide;

    // Development convenience: `cmake --build build --target run` runs from
    // the project root, so a plain relative path still resolves there even
    // though it isn't next to the (build/) executable.
    return "assets/";
}
