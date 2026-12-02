#include "ov/panel_core.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#ifndef PANEL_TEST_SOURCE_DIR
#define PANEL_TEST_SOURCE_DIR "."
#endif

namespace {

int failures = 0;

std::filesystem::path tempTestPath(const std::string &prefix) {
  static const auto seed = std::chrono::steady_clock::now().time_since_epoch().count();
  static unsigned long long counter = 0;
  return std::filesystem::temp_directory_path() /
         (prefix + "_" + std::to_string(seed) + "_" + std::to_string(counter++));
}

void check(bool condition, const char *expression, int line) {
  if (!condition) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
    ++failures;
  }
}

#define CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

bool contains(const std::string &text, const std::string &needle) {
  return text.find(needle) != std::string::npos;
}

std::string readFile(const std::string &path) {
  std::ifstream file(path.c_str());
  std::ostringstream text;
  if (file)
    text << file.rdbuf();
  return text.str();
}

void testRoundTrip() {
  const std::string path = tempTestPath("ov_panel_roundtrip").string() + ".ini";
  ov::panel::Settings settings = ov::panel::defaultSettings();
  settings.targetExecutable = "C:\\Games\\legacy.exe";
  settings.dllPath = "C:\\Wrapper\\bin";
  settings.profilePath = "C:\\Wrapper\\profiles\\legacy.ini";
  settings.configPath = path;
  settings.dxvkDirectory = "C:\\DXVK\\prebuilt";
  settings.theme = 0;
  settings.logLevel = 3;
  settings.renderer = 1;
  settings.scaling = 175;
  settings.fullscreen = 1;
  settings.vsync = 2;
  settings.textureFilter = 1;
  settings.anisotropy = 8;
  settings.msaa = 4;
  settings.d3d11ExceptionMode = 0;
  settings.d3d9BackBufferMirror = 0;
  settings.d3d12DescriptorIncrement = 12;
  settings.d3d12CpuDescriptorHeaps = 0;
  settings.glideLfbMirror = 0;
  settings.glideAbiShape = 2;

  std::vector<std::string> errors;
  CHECK(ov::panel::saveSettings(path, settings, &errors));
  CHECK(errors.empty());
  std::ifstream tempProbe((path + ".tmp").c_str());
  CHECK(!tempProbe.good());

  ov::panel::Settings loaded;
  std::vector<std::string> warnings;
  CHECK(ov::panel::loadSettings(path, &loaded, &warnings));
  CHECK(warnings.empty());
  CHECK(loaded.targetExecutable == settings.targetExecutable);
  CHECK(loaded.dllPath == settings.dllPath);
  CHECK(loaded.profilePath == settings.profilePath);
  CHECK(loaded.configPath == path);
  CHECK(loaded.dxvkDirectory == settings.dxvkDirectory);
  CHECK(loaded.theme == settings.theme);
  CHECK(loaded.logLevel == settings.logLevel);
  CHECK(loaded.renderer == settings.renderer);
  CHECK(loaded.scaling == settings.scaling);
  CHECK(loaded.fullscreen == settings.fullscreen);
  CHECK(loaded.vsync == settings.vsync);
  CHECK(loaded.textureFilter == settings.textureFilter);
  CHECK(loaded.anisotropy == settings.anisotropy);
  CHECK(loaded.msaa == settings.msaa);
  CHECK(loaded.d3d11ExceptionMode == 0);
  CHECK(loaded.d3d9BackBufferMirror == 0);
  CHECK(loaded.d3d12DescriptorIncrement == 12);
  CHECK(loaded.d3d12CpuDescriptorHeaps == 0);
  CHECK(loaded.glideLfbMirror == 0);
  CHECK(loaded.glideAbiShape == 2);
  std::error_code ec;
  std::filesystem::remove(path, ec);
  std::filesystem::remove(path + ".tmp", ec);
}

void testExposedKeys() {
  const std::string path = tempTestPath("ov_panel_keys").string() + ".ini";
  ov::panel::Settings settings = ov::panel::defaultSettings();
  settings.targetExecutable = "keys.exe";
  settings.dllPath = "keys.dll";
  settings.profilePath = "keys.profile";
  settings.configPath = path;
  settings.dxvkDirectory = "/tmp/user-dxvk";
  settings.theme = 2;
  settings.logLevel = 2;
  settings.renderer = 1;
  settings.scaling = 123;
  settings.fullscreen = 1;
  settings.vsync = 2;
  settings.textureFilter = 1;
  settings.anisotropy = 7;
  settings.msaa = 2;
  settings.d3d9BackBufferMirror = 0;
  settings.d3d11ExceptionMode = 0;
  settings.d3d12DescriptorIncrement = 9;
  settings.d3d12CpuDescriptorHeaps = 0;
  settings.glideLfbMirror = 0;
  settings.glideAbiShape = 2;

  std::vector<std::string> errors;
  CHECK(ov::panel::saveSettings(path, settings, &errors));
  CHECK(errors.empty());
  const std::string text = readFile(path);
  const char *const keys[] = {
      "[general]", "targetexecutable=", "dllpath=",      "profilepath=", "configpath=",
      "theme=",    "loglevel=",         "renderer=",     "scaling=",     "fullscreen=",
      "vsync=",    "[d3d]",             "texturefilter=", "anisotropy=", "msaa=",
      "[d3d9]",    "backbuffermirror=", "[d3d11]",       "exceptionmode=",
      "[d3d12]",   "descriptorincrement=", "cpudescriptorheaps=",
      "[glide]",   "lfbmirror=",        "abishape=", "[dxvk]", "directory="};
  for (const char *key : keys)
    CHECK(contains(text, key));

  ov::panel::Settings loaded;
  std::vector<std::string> warnings;
  CHECK(ov::panel::loadSettings(path, &loaded, &warnings));
  CHECK(warnings.empty());
  CHECK(loaded.targetExecutable == settings.targetExecutable);
  CHECK(loaded.dllPath == settings.dllPath);
  CHECK(loaded.profilePath == settings.profilePath);
  CHECK(loaded.configPath == settings.configPath);
  CHECK(loaded.dxvkDirectory == settings.dxvkDirectory);
  CHECK(loaded.theme == 2);
  CHECK(loaded.logLevel == settings.logLevel);
  CHECK(loaded.renderer == settings.renderer);
  CHECK(loaded.scaling == settings.scaling);
  CHECK(loaded.fullscreen == settings.fullscreen);
  CHECK(loaded.vsync == settings.vsync);
  CHECK(loaded.textureFilter == settings.textureFilter);
  CHECK(loaded.anisotropy == settings.anisotropy);
  CHECK(loaded.msaa == settings.msaa);
  CHECK(loaded.d3d9BackBufferMirror == settings.d3d9BackBufferMirror);
  CHECK(loaded.d3d11ExceptionMode == settings.d3d11ExceptionMode);
  CHECK(loaded.d3d12DescriptorIncrement == settings.d3d12DescriptorIncrement);
  CHECK(loaded.d3d12CpuDescriptorHeaps == settings.d3d12CpuDescriptorHeaps);
  CHECK(loaded.glideLfbMirror == settings.glideLfbMirror);
  CHECK(loaded.glideAbiShape == settings.glideAbiShape);
  std::error_code ec;
  std::filesystem::remove(path, ec);
}

void testSaveFailure() {
  const std::string missingDir = (tempTestPath("ov_panel_no_dir") / "config.ini").string();
  std::remove(missingDir.c_str());
  ov::panel::Settings settings = ov::panel::defaultSettings();
  std::vector<std::string> errors;
  CHECK(!ov::panel::saveSettings(missingDir, settings, &errors));
  CHECK(!errors.empty());
  bool detailed = false;
  for (const std::string &error : errors)
    detailed = detailed || contains(error, "Save failed:");
  CHECK(detailed);
  std::ifstream probe(missingDir.c_str());
  CHECK(!probe.good());

  const std::string path = tempTestPath("ov_panel_preserve").string() + ".ini";
  settings = ov::panel::defaultSettings();
  std::vector<std::string> ignored;
  CHECK(ov::panel::saveSettings(path, settings, &ignored));
  ov::panel::Settings bad = settings;
  bad.d3d11ExceptionMode = 1;
  std::vector<std::string> errors2;
  CHECK(!ov::panel::saveSettings(path, bad, &errors2));
  ov::panel::Settings loaded;
  std::vector<std::string> warnings;
  CHECK(ov::panel::loadSettings(path, &loaded, &warnings));
  CHECK(loaded.d3d11ExceptionMode == 0);

  ov::panel::Settings noPath = settings;
  noPath.configPath.clear();
  std::vector<std::string> pathErrors;
  CHECK(!ov::panel::saveSettings("", noPath, &pathErrors));
  CHECK(!pathErrors.empty());
  std::error_code ec;
  std::filesystem::remove(path, ec);
  std::filesystem::remove(missingDir, ec);
  std::filesystem::remove(std::filesystem::path(missingDir).parent_path(), ec);
}

void testInvalidInput() {
  const std::string path = tempTestPath("ov_panel_invalid").string() + ".ini";
  std::ofstream file(path.c_str());
  file << "[general]\n"
          "theme=7\n"
          "renderer=9\n"
          "scaling=9000\n"
          "loglevel=-2\n"
          "fullscreen=maybe\n"
          "[d3d]\n"
          "anisotropy=0\n"
          "texturefilter=9\n"
          "[d3d11]\n"
          "exceptionmode=3\n"
          "[d3d12]\n"
          "descriptorincrement=0\n"
          "[glide]\n"
          "abishape=3\n";
  file.close();

  ov::panel::Settings loaded;
  std::vector<std::string> warnings;
  CHECK(ov::panel::loadSettings(path, &loaded, &warnings));
  CHECK(warnings.size() >= 10);
  CHECK(loaded.theme == ov::panel::defaultSettings().theme);
  CHECK(loaded.renderer == ov::panel::defaultSettings().renderer);
  CHECK(loaded.scaling == ov::panel::defaultSettings().scaling);
  CHECK(loaded.logLevel == ov::panel::defaultSettings().logLevel);
  CHECK(loaded.fullscreen == ov::panel::defaultSettings().fullscreen);
  CHECK(loaded.anisotropy == ov::panel::defaultSettings().anisotropy);
  CHECK(loaded.textureFilter == ov::panel::defaultSettings().textureFilter);
  CHECK(loaded.d3d11ExceptionMode == 0);
  CHECK(loaded.d3d12DescriptorIncrement == 1);
  CHECK(loaded.glideAbiShape == 2);

  ov::panel::Settings bad = ov::panel::defaultSettings();
  bad.d3d11ExceptionMode = 1;
  bad.glideAbiShape = 3;
  bad.configPath.clear();
  std::vector<std::string> errors;
  CHECK(!ov::panel::validate(bad, &errors));
  CHECK(errors.size() == 3);
  CHECK(!ov::panel::saveSettings(path, bad, &errors));
  CHECK(errors.size() == 6);

  const std::string missing = tempTestPath("ov_panel_missing").string() + ".ini";
  std::remove(missing.c_str());
  ov::panel::Settings fallback;
  std::vector<std::string> missingWarnings;
  CHECK(ov::panel::loadSettings(missing, &fallback, &missingWarnings));
  CHECK(missingWarnings.size() == 1);
  CHECK(fallback.renderer == ov::panel::defaultSettings().renderer);
  std::error_code ec;
  std::filesystem::remove(path, ec);
  std::filesystem::remove(missing, ec);
}

void testStatusLabels() {
  CHECK(std::string(ov::panel::statusLabel(ov::panel::FeatureStatus::Implemented)) ==
        "Implemented");
  CHECK(std::string(ov::panel::statusLabel(ov::panel::FeatureStatus::Approximated)) ==
        "Approximated");
  CHECK(std::string(ov::panel::statusLabel(ov::panel::FeatureStatus::Unsupported)) ==
        "Unsupported");
  CHECK(std::string(ov::panel::statusLabel(ov::panel::FeatureStatus::HardwareOnly)) ==
        "Hardware-only");
  for (int i = 0; i < 4; ++i) {
    const auto status = static_cast<ov::panel::FeatureStatus>(i);
    CHECK(std::string(ov::panel::statusMeaning(status)).size() > 20);
  }

  CHECK(ov::panel::statusMatrix().size() == 10);
  for (const ov::panel::StatusCounts &row : ov::panel::statusMatrix()) {
    CHECK(row.total == row.implemented + row.approximated + row.unsupported + row.hardwareOnly);
  }
  const ov::panel::StatusCounts total = ov::panel::statusTotal();
  CHECK(total.total == 1437);
  CHECK(total.implemented == 705);
  CHECK(total.approximated == 283);
  CHECK(total.unsupported == 420);
  CHECK(total.hardwareOnly == 29);
}

void testRequiredLimitations() {
  const char *const required[] = {
      "not dgVoodoo2",
      "no equivalence claim",
      "Software rasterizer",
      "optional Vulkan runtime provides device discovery only",
      "Control Panel/core validator do not download, stage, load or execute DXVK DLLs",
      "PowerShell installer downloads upstream DXVK releases and stages selected",
      "checks file presence and PE headers only",
      "Backend selection stays Software",
      "Hardware-only rows are gaps, not implementations",
      "E_NOTIMPL",
      "D3D8 is UNVERIFIED",
      "exact ABI parity is not claimed",
      "not an exact Glide 3.x ABI",
      "no grDrawVertexArrayContiguous export",
      "partial grGet",
      "simplified software LFB",
      "no WSI/retrace/GPU-visible LFB",
      "D3D7 state blocks do not restore transforms or lights",
      "D3D8/9 legacy blocks record render/stage/FVF state only",
      "D3D9 type 8 (EVENT) is serial-derived, not GPU timing",
      "D3D11 shaders are opaque",
      "Map(READ)",
      "CPU mirror",
      "D3D12 has no GPU execution or timeline",
  };
  const std::vector<std::string> limits = ov::panel::limitationText();
  CHECK(limits.size() >= 16);
  for (const char *needle : required) {
    bool found = false;
    for (const std::string &line : limits)
      found = found || contains(line, needle);
    CHECK(found);
  }

  // README copy is owned by a parallel branch; assert only the stable subset
  // here until that branch replaces its Vulkan-specific limitation lines.
  const char *const readmeRequired[] = {
      "not dgVoodoo2",           "no equivalence claim",     "Software rasterizer",
      "Hardware-only rows are gaps", "E_NOTIMPL",            "D3D8 is UNVERIFIED",
      "exact ABI parity is not claimed", "not an exact Glide 3.x ABI",
      "D3D12 has no GPU execution or timeline"};
  const std::string readme = readFile(std::string(PANEL_TEST_SOURCE_DIR) + "/panel/README.md");
  CHECK(!readme.empty());
  for (const char *needle : readmeRequired)
    CHECK(contains(readme, needle));
}

void testForbiddenWording() {
  const char *const forbidden[] = {"drop-in", "100%", "full support", "works like dgVoodoo2",
                                   "equivalent", "Implemented*", "N/A", "beta"};
  for (const std::string &line : ov::panel::limitationText()) {
    for (const char *needle : forbidden)
      CHECK(!contains(line, needle));
  }
  const std::string readme = readFile(std::string(PANEL_TEST_SOURCE_DIR) + "/panel/README.md");
  for (const char *needle : forbidden)
    CHECK(!contains(readme, needle));
}

void testCAbiOnly() {
  const std::string root(PANEL_TEST_SOURCE_DIR);
  const char *const files[] = {"/panel/src/panel_core.cpp", "/panel/src/panel_win32.cpp",
                               "/panel/include/ov/panel_core.h"};
  const char *const forbidden[] = {"ov/config.h", "ov/backend.h", "ov/compat/",
                                   "ov::Config", "ov::Backend"};
  for (const char *file : files) {
    const std::string text = readFile(root + file);
    CHECK(!text.empty());
    for (const char *needle : forbidden)
      CHECK(!contains(text, needle));
  }
}

} // namespace

int main() {
  testRoundTrip();
  testExposedKeys();
  testSaveFailure();
  testInvalidInput();
  testStatusLabels();
  testRequiredLimitations();
  testForbiddenWording();
  testCAbiOnly();
  if (failures != 0)
    return 1;
  std::printf("panel core tests passed\n");
  return 0;
}
