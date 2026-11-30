#pragma once

#include <string>
#include <vector>

namespace ov {
namespace panel {

// Labels are the four statuses defined in docs/FEATURE_MATRIX.md.
enum class FeatureStatus { Implemented, Approximated, Unsupported, HardwareOnly };

const char *statusLabel(FeatureStatus status);
const char *statusMeaning(FeatureStatus status);

struct StatusCounts {
  const char *area = "";
  int total = 0;
  int implemented = 0;
  int approximated = 0;
  int unsupported = 0;
  int hardwareOnly = 0;
};

// Snapshot of the Counts table in docs/FEATURE_MATRIX.md. It is a source/ABI
// inventory, not a runtime qualification or a parity claim.
const std::vector<StatusCounts> &statusMatrix();
StatusCounts statusTotal();

// Canonical honest-limitation copy shared by the UI and its tests.
const std::vector<std::string> &limitationText();

struct Settings {
  std::string targetExecutable;
  std::string dllPath;
  std::string profilePath;
  std::string configPath = "openvoodoo.ini";
  std::string dxvkDirectory;  // user-supplied prebuilt DXVK DLLs; never loaded by this tree
  int theme = 2;              // 0 light, 1 dark, 2 follow OS preference
  int logLevel = 1;           // 0 off, 1 info, 2 warn, 3 verbose
  int renderer = 0;           // 0 software; 1 is a legacy value with no Vulkan runtime
  int scaling = 100;          // percent
  int fullscreen = 0;         // 0 windowed, 1 fullscreen
  int vsync = 0;              // 0 off, 1 on, 2 adaptive (recorded only)
  int textureFilter = 0;      // 0 nearest, 1 bilinear
  int anisotropy = 1;         // recorded only
  int msaa = 0;               // recorded only
  int d3d11ExceptionMode = 0; // zero-only
  int d3d9BackBufferMirror = 1;
  int d3d12DescriptorIncrement = 1; // shim token stride
  int d3d12CpuDescriptorHeaps = 1;
  int glideLfbMirror = 1;
  int glideAbiShape = 2;      // 2.x-shaped signatures only
};

Settings defaultSettings();

bool loadSettings(const std::string &path, Settings *settings,
                  std::vector<std::string> *warnings);
bool saveSettings(const std::string &path, const Settings &settings,
                  std::vector<std::string> *errors);
bool validate(const Settings &settings, std::vector<std::string> *errors);

} // namespace panel
} // namespace ov
