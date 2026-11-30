#pragma once

#include <string>
#include <vector>

namespace ov {

// Result of inspecting a user-supplied directory of prebuilt DXVK DLLs.
// Inspection reads file metadata and PE headers only: no DXVK DLL is loaded,
// copied, downloaded, executed or validated against a real DXVK release.
enum class DxvkStatus {
  Ok,
  NotConfigured,
  MissingDirectory,
  MissingFile,
  InvalidFile
};

struct DxvkLayout {
  DxvkStatus status = DxvkStatus::NotConfigured;
  std::string directory;
  std::vector<std::string> files;
  std::string error;
};

const char *dxvkStatusName(DxvkStatus status);
const char *dxvkDirectoryEnvVar();
const char *dxvkDirectoryConfigKey();

DxvkLayout validateDxvkDirectory(const std::string &directory);

// Directory comes from OV_DXVK_DIR, then [dxvk] directory in configPath.
// A null or empty configPath skips the INI lookup entirely.
DxvkLayout resolveDxvkDirectory(const char *configPath = nullptr);

} // namespace ov
