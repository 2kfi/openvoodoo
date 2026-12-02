#include "ov/panel_core.h"

#include "ov/ov.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fstream>

namespace ov {
namespace panel {
namespace {

void note(std::vector<std::string> *messages, const std::string &message) {
  if (messages != nullptr)
    messages->push_back(message);
}

std::string errnoDetail() {
  return errno == 0 ? std::string() : std::string(std::strerror(errno));
}

void saveError(std::vector<std::string> *errors, const std::string &action,
               const std::string &path, const std::string &detail) {
  note(errors, "Save failed: " + action + " '" + path + "'" +
                   (detail.empty() ? std::string() : " (" + detail + ")") + ".");
}

#ifdef _WIN32
std::wstring toWide(const std::string &value) {
  if (value.empty())
    return std::wstring();
  const int count =
      MultiByteToWideChar(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), nullptr, 0);
  if (count <= 0)
    return std::wstring();
  std::wstring result(static_cast<size_t>(count), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), &result[0], count);
  return result;
}

std::string win32Detail(DWORD code) {
  return "Win32 error " + std::to_string(code);
}
#endif

const char *const kStatusLabels[] = {"Implemented", "Approximated", "Unsupported", "Hardware-only"};

const char *const kStatusMeanings[] = {
    "Source assigns a function that performs real shim work (create, store, validate, draw, "
    "blit, map or COM identity).",
    "A function is assigned, but behavior is software-only, fixed, zeroed, pass-through or a "
    "no-op success.",
    "Arity-correct stub or explicit E_NOTIMPL; no useful behavior is provided.",
    "Unimplemented behavior whose correct semantics require GPU/driver/WSI (adapter, residency, "
    "fence, shared handle, query timing, frame statistics, scanout). The source still uses a "
    "stub or zero placeholder; this is a gap, not an implementation."};

const char *const kLimitations[] = {
    "Software rasterizer is the fallback, not hardware acceleration.",
    "No native Windows runtime validation in this tree; this UI has not been run on Windows here.",
    "No GPU or WSI rendering validation; the optional Vulkan runtime provides device discovery only and does not create a renderer.",
    "The Control Panel/core validator do not download, stage, load or execute DXVK DLLs. "
    "The separate PowerShell installer downloads upstream DXVK releases and stages selected "
    "files game-locally; DXVK remains separate and is never an OpenVoodoo renderer.",
    "DXVK configuration (OV_DXVK_DIR or [dxvk] directory) checks file presence and PE headers "
    "only, not real DXVK behavior.",
    "Backend selection stays Software; DXVK settings do not change it and imply no equivalence.",
    "Hardware-only rows are gaps, not implementations; unsupported/missing slots return E_NOTIMPL.",
    "D3D8 is UNVERIFIED: exact ABI parity is not claimed; method names and slots are "
    "MinGW-w64-derived.",
    "Glide 2.x-shaped ABI is not an exact Glide 3.x ABI: no grDrawVertexArrayContiguous export, "
    "partial grGet, simplified software LFB, no WSI/retrace/GPU-visible LFB.",
    "D3D7 state blocks do not restore transforms or lights; D3D8/9 legacy blocks record "
    "render/stage/FVF state only.",
    "D3D9 type 8 (EVENT) is serial-derived, not GPU timing.",
    "D3D11 shaders are opaque and Map(READ) returns a CPU mirror, not GPU readback.",
    "D3D12 has no GPU execution or timeline; fences, heaps and queries are CPU-side objects.",
    "D3D12 SetName is a stub; descriptor handles/increments are shim values.",
    "D3D11 exception mode is zero-only; GetBackBuffer returns a CPU-mirror snapshot.",
    "This panel is not dgVoodoo2 and makes no equivalence claim."};

const StatusCounts kMatrix[] = {
    {"DirectDraw", 198, 82, 97, 19, 0}, {"Direct3D 7", 67, 43, 16, 8, 0},
    {"Direct3D 8", 158, 91, 34, 33, 0}, {"Direct3D 9", 190, 84, 23, 83, 0},
    {"Direct3D 10", 203, 98, 27, 74, 4}, {"Direct3D 11", 291, 134, 34, 119, 4},
    {"Direct3D 12", 209, 88, 19, 81, 21}, {"Glide", 62, 26, 33, 3, 0},
    {"C ABI", 29, 29, 0, 0, 0}, {"Rust wrapper", 30, 30, 0, 0, 0}};

int readInt(OVConfig *config, const char *key, int fallback, int min, int max,
            std::vector<std::string> *warnings) {
  const std::string raw = ov_config_get_string(config, key, "");
  if (raw.empty())
    return fallback;
  char *end = nullptr;
  const long parsed = std::strtol(raw.c_str(), &end, 10);
  if (end == raw.c_str() || *end != '\0' || parsed < min || parsed > max) {
    note(warnings, std::string("Invalid value for ") + key + "; using default " +
                       std::to_string(fallback) + ".");
    return fallback;
  }
  return static_cast<int>(parsed);
}

int readBool(OVConfig *config, const char *key, int fallback, std::vector<std::string> *warnings) {
  const std::string raw = ov_config_get_string(config, key, "");
  if (raw.empty())
    return fallback;
  const int parsed = ov_config_get_bool(config, key, fallback != 0) ? 1 : 0;
  if (raw != "true" && raw != "false" && raw != "1" && raw != "0" && raw != "on" &&
      raw != "off" && raw != "yes" && raw != "no") {
    note(warnings, std::string("Invalid value for ") + key + "; using default " +
                       std::to_string(fallback) + ".");
    return fallback;
  }
  return parsed;
}

std::string readText(OVConfig *config, const char *key, const std::string &fallback) {
  return ov_config_get_string(config, key, fallback.c_str());
}

void writeInt(OVConfig *config, const char *key, int value) {
  ov_config_set_int(config, key, value);
}

void writeBool(OVConfig *config, const char *key, int value) {
  ov_config_set_bool(config, key, value != 0);
}

void writeSettings(OVConfig *config, const std::string &path, const Settings &s) {
  ov_config_set_string(config, "general.targetexecutable", s.targetExecutable.c_str());
  ov_config_set_string(config, "general.dllpath", s.dllPath.c_str());
  ov_config_set_string(config, "general.profilepath", s.profilePath.c_str());
  ov_config_set_string(config, "general.configpath", path.c_str());
  ov_config_set_string(config, "dxvk.directory", s.dxvkDirectory.c_str());
  writeInt(config, "general.theme", s.theme);
  writeInt(config, "general.loglevel", s.logLevel);
  writeInt(config, "general.renderer", s.renderer);
  writeInt(config, "general.scaling", s.scaling);
  writeBool(config, "general.fullscreen", s.fullscreen);
  writeInt(config, "general.vsync", s.vsync);
  writeInt(config, "d3d.texturefilter", s.textureFilter);
  writeInt(config, "d3d.anisotropy", s.anisotropy);
  writeInt(config, "d3d.msaa", s.msaa);
  writeInt(config, "d3d9.backbuffermirror", s.d3d9BackBufferMirror);
  writeInt(config, "d3d11.exceptionmode", s.d3d11ExceptionMode);
  writeInt(config, "d3d12.descriptorincrement", s.d3d12DescriptorIncrement);
  writeBool(config, "d3d12.cpudescriptorheaps", s.d3d12CpuDescriptorHeaps);
  writeBool(config, "glide.lfbmirror", s.glideLfbMirror);
  writeInt(config, "glide.abishape", s.glideAbiShape);
}

} // namespace

const char *statusLabel(FeatureStatus status) {
  return kStatusLabels[static_cast<int>(status)];
}

const char *statusMeaning(FeatureStatus status) {
  return kStatusMeanings[static_cast<int>(status)];
}

const std::vector<std::string> &limitationText() {
  static const std::vector<std::string> text(
      kLimitations, kLimitations + sizeof(kLimitations) / sizeof(kLimitations[0]));
  return text;
}

const std::vector<StatusCounts> &statusMatrix() {
  static const std::vector<StatusCounts> matrix(kMatrix, kMatrix + sizeof(kMatrix) / sizeof(kMatrix[0]));
  return matrix;
}

StatusCounts statusTotal() {
  StatusCounts total{"Total", 0, 0, 0, 0, 0};
  for (const StatusCounts &row : statusMatrix()) {
    total.total += row.total;
    total.implemented += row.implemented;
    total.approximated += row.approximated;
    total.unsupported += row.unsupported;
    total.hardwareOnly += row.hardwareOnly;
  }
  return total;
}

Settings defaultSettings() { return Settings(); }

bool validate(const Settings &s, std::vector<std::string> *errors) {
  const size_t before = errors == nullptr ? 0 : errors->size();
  if (s.theme < 0 || s.theme > 2)
    note(errors, "Theme must be light (0), dark (1) or follow OS (2).");
  if (s.logLevel < 0 || s.logLevel > 3)
    note(errors, "Logging level must be 0-3.");
  if (s.renderer < 0 || s.renderer > 1)
    note(errors, "Renderer must be Software (0); value 1 is a legacy preference with no runtime effect.");
  if (s.scaling < 50 || s.scaling > 400)
    note(errors, "Scaling must be between 50 and 400 percent.");
  if (s.vsync < 0 || s.vsync > 2)
    note(errors, "VSync behavior must be 0-2.");
  if (s.textureFilter < 0 || s.textureFilter > 1)
    note(errors, "Texture filtering must be nearest (0) or bilinear (1).");
  if (s.anisotropy < 1 || s.anisotropy > 16)
    note(errors, "Anisotropy must be between 1 and 16.");
  if (s.msaa < 0 || s.msaa > 4)
    note(errors, "MSAA setting must be between 0 and 4 samples.");
  if (s.d3d11ExceptionMode != 0)
    note(errors, "D3D11 exception mode is zero-only; no exception flags are accepted.");
  if (s.d3d12DescriptorIncrement < 1 || s.d3d12DescriptorIncrement > 255)
    note(errors, "D3D12 descriptor increment must be a shim stride between 1 and 255.");
  if (s.glideAbiShape != 2)
    note(errors, "Glide ABI shape must be 2 (2.x-shaped signatures).");
  if (s.configPath.empty())
    note(errors, "A config file path is required.");
  return errors == nullptr || errors->size() == before;
}

bool loadSettings(const std::string &path, Settings *settings,
                  std::vector<std::string> *warnings) {
  if (settings == nullptr)
    return false;
  Settings s = defaultSettings();
  std::ifstream probe(path);
  if (!probe) {
    note(warnings, "Config file not found; using defaults.");
    *settings = s;
    return true;
  }

  OVConfig *config = ov_config_load(path.c_str());
  if (config == nullptr)
    return false;

  s.configPath = path;
  s.dxvkDirectory = readText(config, "dxvk.directory", s.dxvkDirectory);
  s.targetExecutable = readText(config, "general.targetexecutable", s.targetExecutable);
  s.dllPath = readText(config, "general.dllpath", s.dllPath);
  s.profilePath = readText(config, "general.profilepath", s.profilePath);
  s.theme = readInt(config, "general.theme", s.theme, 0, 2, warnings);
  s.logLevel = readInt(config, "general.loglevel", s.logLevel, 0, 3, warnings);
  s.renderer = readInt(config, "general.renderer", s.renderer, 0, 1, warnings);
  s.scaling = readInt(config, "general.scaling", s.scaling, 50, 400, warnings);
  s.fullscreen = readBool(config, "general.fullscreen", s.fullscreen, warnings);
  s.vsync = readInt(config, "general.vsync", s.vsync, 0, 2, warnings);
  s.textureFilter = readInt(config, "d3d.texturefilter", s.textureFilter, 0, 1, warnings);
  s.anisotropy = readInt(config, "d3d.anisotropy", s.anisotropy, 1, 16, warnings);
  s.msaa = readInt(config, "d3d.msaa", s.msaa, 0, 4, warnings);
  s.d3d9BackBufferMirror =
      readInt(config, "d3d9.backbuffermirror", s.d3d9BackBufferMirror, 0, 1, warnings);
  s.d3d11ExceptionMode =
      readInt(config, "d3d11.exceptionmode", s.d3d11ExceptionMode, 0, 0, warnings);
  s.d3d12DescriptorIncrement =
      readInt(config, "d3d12.descriptorincrement", s.d3d12DescriptorIncrement, 1, 255, warnings);
  s.d3d12CpuDescriptorHeaps =
      readBool(config, "d3d12.cpudescriptorheaps", s.d3d12CpuDescriptorHeaps, warnings);
  s.glideLfbMirror = readBool(config, "glide.lfbmirror", s.glideLfbMirror, warnings);
  s.glideAbiShape = readInt(config, "glide.abishape", s.glideAbiShape, 2, 2, warnings);

  ov_config_free(config);
  *settings = s;
  return true;
}

bool saveSettings(const std::string &path, const Settings &settings,
                  std::vector<std::string> *errors) {
  if (!validate(settings, errors) || path.empty()) {
    if (path.empty())
      note(errors, "Save failed: no config file path was provided.");
    return false;
  }

  // Never truncate the target: write a sibling temp file, then replace atomically.
  const std::string temp = path + ".tmp";
  std::remove(temp.c_str());

  OVConfig *config = ov_config_load(path.c_str());
  if (config == nullptr) {
    std::ofstream create(temp, std::ios::trunc);
    if (!create) {
      saveError(errors, "could not create temporary file", temp, errnoDetail());
      return false;
    }
    create.close();
    config = ov_config_load(temp.c_str());
    if (config == nullptr) {
      saveError(errors, "could not open temporary file", temp, "");
      std::remove(temp.c_str());
      return false;
    }
  }

  writeSettings(config, path, settings);
  const int saved = ov_config_save(config, temp.c_str());
  ov_config_free(config);
  if (saved != 1) {
    saveError(errors, "could not write temporary file", temp, errnoDetail());
    std::remove(temp.c_str());
    return false;
  }

  bool replaced = false;
  std::string detail;
#ifdef _WIN32
  const std::wstring targetWide = toWide(path);
  const std::wstring tempWide = toWide(temp);
  replaced = ReplaceFileW(targetWide.c_str(), tempWide.c_str(), nullptr, 0, nullptr, nullptr) != 0;
  if (!replaced && GetLastError() == ERROR_FILE_NOT_FOUND)
    replaced = MoveFileExW(tempWide.c_str(), targetWide.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
  if (!replaced)
    detail = win32Detail(GetLastError());
#else
  replaced = std::rename(temp.c_str(), path.c_str()) == 0;
  if (!replaced)
    detail = errnoDetail();
#endif
  if (!replaced) {
    saveError(errors, "could not replace", path, detail);
    std::remove(temp.c_str());
    return false;
  }
  return true;
}

} // namespace panel
} // namespace ov
