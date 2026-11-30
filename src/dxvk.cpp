#include "ov/dxvk.h"

#include "ov/config.h"

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <ios>
#include <system_error>

namespace ov {
namespace {

namespace fs = std::filesystem;

const char *const kEnvVar = "OV_DXVK_DIR";
const char *const kConfigKey = "dxvk.directory";
constexpr unsigned kImageFileDll = 0x2000;

DxvkLayout failure(DxvkStatus status, const std::string &message) {
  DxvkLayout layout;
  layout.status = status;
  layout.error = message;
  return layout;
}

bool isPeDll(const fs::path &path) {
  std::ifstream file(path, std::ios::binary);
  if (!file)
    return false;

  std::array<unsigned char, 64> dos{};
  file.read(reinterpret_cast<char *>(dos.data()), static_cast<std::streamsize>(dos.size()));
  if (file.gcount() != static_cast<std::streamsize>(dos.size()) || dos[0] != 'M' || dos[1] != 'Z')
    return false;

  unsigned long offset = 0;
  for (int i = 0; i < 4; ++i)
    offset |= static_cast<unsigned long>(dos[0x3c + i]) << (8 * i);
  if (offset < dos.size())
    return false;

  file.clear();
  file.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
  std::array<unsigned char, 24> pe{};
  file.read(reinterpret_cast<char *>(pe.data()), static_cast<std::streamsize>(pe.size()));
  if (file.gcount() != static_cast<std::streamsize>(pe.size()) || pe[0] != 'P' || pe[1] != 'E' ||
      pe[2] != 0 || pe[3] != 0)
    return false;

  const unsigned characteristics =
      static_cast<unsigned>(pe[22]) | (static_cast<unsigned>(pe[23]) << 8);
  return (characteristics & kImageFileDll) != 0;
}

} // namespace

const char *dxvkStatusName(DxvkStatus status) {
  switch (status) {
  case DxvkStatus::Ok:
    return "Ok";
  case DxvkStatus::NotConfigured:
    return "NotConfigured";
  case DxvkStatus::MissingDirectory:
    return "MissingDirectory";
  case DxvkStatus::MissingFile:
    return "MissingFile";
  case DxvkStatus::InvalidFile:
    return "InvalidFile";
  }
  return "Unknown";
}

const char *dxvkDirectoryEnvVar() { return kEnvVar; }

const char *dxvkDirectoryConfigKey() { return kConfigKey; }

DxvkLayout validateDxvkDirectory(const std::string &directory) {
  std::error_code ec;
  const fs::path root(directory);
  if (directory.empty() || !fs::is_directory(root, ec))
    return failure(DxvkStatus::MissingDirectory,
                   "DXVK directory '" + directory +
                       "' does not exist or is not a directory. Supply your own prebuilt DXVK "
                       "DLLs; OpenVoodoo does not download or bundle DXVK DLLs.");

  static const char *const required[] = {"d3d11.dll", "dxgi.dll"};
  static const char *const optional[] = {"d3d9.dll"};
  std::vector<std::string> missing;
  for (const char *name : required) {
    if (!fs::is_regular_file(root / name, ec))
      missing.push_back(name);
  }
  if (!missing.empty()) {
    std::string message = "DXVK directory '" + directory + "' is missing required prebuilt DLL(s): ";
    for (size_t i = 0; i < missing.size(); ++i) {
      if (i != 0)
        message += ", ";
      message += missing[i];
    }
    message += ". Only files you supply are inspected; no DXVK DLL is downloaded.";
    return failure(DxvkStatus::MissingFile, message);
  }

  DxvkLayout layout;
  layout.status = DxvkStatus::Ok;
  layout.directory = directory;
  for (const char *name : required) {
    const fs::path file = root / name;
    if (!isPeDll(file))
      return failure(DxvkStatus::InvalidFile,
                     "DXVK file '" + file.string() +
                         "' is not a PE DLL (expected MZ/PE signatures and the DLL flag). "
                         "No DXVK DLL was loaded or executed.");
    layout.files.push_back(file.string());
  }
  for (const char *name : optional) {
    const fs::path file = root / name;
    if (!fs::is_regular_file(file, ec))
      continue;
    if (!isPeDll(file))
      return failure(DxvkStatus::InvalidFile,
                     "DXVK file '" + file.string() +
                         "' is not a PE DLL (expected MZ/PE signatures and the DLL flag). "
                         "No DXVK DLL was loaded or executed.");
    layout.files.push_back(file.string());
  }
  return layout;
}

DxvkLayout resolveDxvkDirectory(const char *configPath) {
  const char *env = std::getenv(kEnvVar);
  if (env != nullptr && *env != '\0')
    return validateDxvkDirectory(env);

  if (configPath != nullptr && *configPath != '\0') {
    const Config config(configPath);
    const std::string configured = config.getString(kConfigKey, "");
    if (!configured.empty())
      return validateDxvkDirectory(configured);
  }

  return failure(DxvkStatus::NotConfigured,
                 "DXVK prebuilt binaries are not configured. Set " + std::string(kEnvVar) +
                     " or [dxvk] directory in the INI to a directory containing your own "
                     "d3d11.dll and dxgi.dll. This tree does not download, bundle, load or "
                     "launch DXVK DLLs.");
}

} // namespace ov
