#include "ov/ov.h"
#include "ov/panel_core.h"

#include <windows.h>
#include <commctrl.h>

#include <cstdlib>
#include <cstring>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr int kTabCount = 7;
constexpr int kIdTabBase = 1000;
constexpr int kIdSave = 2000;
constexpr int kIdLoad = 2001;
constexpr int kIdDefaults = 2002;
constexpr int kIdNextTab = 2003;
constexpr int kIdPrevTab = 2004;
constexpr UINT kWmDpiChanged = 0x02e0;
constexpr UINT kWmThemeChanged = 0x031a;

const wchar_t *const kTabLabels[kTabCount] = {
    L"General", L"DirectDraw", L"Direct3D 7/8/9", L"Direct3D 10/11/12",
    L"Glide",   L"Diagnostics", L"About"};
const int kTabWidths[kTabCount] = {88, 104, 128, 150, 76, 112, 80};

enum class BindingKind { Text, Number, Choice, Bool, Static };

struct Binding {
  int tab = 0;
  BindingKind kind = BindingKind::Static;
  int row = 0;
  int col = 0;
  int width = 260;
  std::wstring label;
  std::wstring tooltip;
  std::string *text = nullptr;
  int *number = nullptr;
  bool *flag = nullptr;
  int minValue = 0;
  int maxValue = 0;
  std::vector<std::wstring> choices;
  std::wstring staticValue;
  HWND labelWindow = nullptr;
  HWND control = nullptr;
};

struct AppState {
  ov::panel::Settings settings;
  std::vector<Binding> bindings;
  std::vector<HWND> tabButtons;
  HWND tooltip = nullptr;
  int activeTab = 0;
  int dpi = 96;
  int nextRow[kTabCount][2] = {};
  std::wstring status;
  std::vector<std::wstring> notices;
  HBRUSH backgroundBrush = nullptr;
  HBRUSH panelBrush = nullptr;
  HBRUSH fieldBrush = nullptr;
  HBRUSH warningBrush = nullptr;
  int effectiveTheme = 1;
  bool highContrast = false;
};

struct Palette {
  COLORREF background;
  COLORREF panel;
  COLORREF field;
  COLORREF border;
  COLORREF text;
  COLORREF muted;
  COLORREF accent;
  COLORREF accentText;
  COLORREF warning;
  COLORREF warningText;
};

Palette palette(bool dark, bool highContrast) {
  if (highContrast) {
    return {GetSysColor(COLOR_WINDOW),        GetSysColor(COLOR_3DFACE),
            GetSysColor(COLOR_WINDOW),        GetSysColor(COLOR_WINDOWFRAME),
            GetSysColor(COLOR_WINDOWTEXT),    GetSysColor(COLOR_GRAYTEXT),
            GetSysColor(COLOR_HIGHLIGHT),     GetSysColor(COLOR_HIGHLIGHTTEXT),
            GetSysColor(COLOR_3DFACE),        GetSysColor(COLOR_WINDOWTEXT)};
  }
  if (dark) {
    return {RGB(21, 25, 31),  RGB(29, 35, 43),  RGB(40, 47, 57), RGB(75, 86, 100),
            RGB(230, 237, 245), RGB(151, 164, 179), RGB(70, 139, 210), RGB(255, 255, 255),
            RGB(68, 51, 26), RGB(255, 224, 170)};
  }
  return {RGB(241, 243, 246), RGB(255, 255, 255), RGB(251, 252, 253), RGB(145, 156, 169),
          RGB(28, 36, 46),   RGB(86, 97, 110),  RGB(32, 96, 166),  RGB(255, 255, 255),
          RGB(255, 246, 220), RGB(94, 64, 18)};
}

using SetDpiAwarenessFn = BOOL(WINAPI *)(void *);
using GetDpiForWindowFn = UINT(WINAPI *)(HWND);

template <typename Fn> Fn castProc(FARPROC proc) {
  Fn result = nullptr;
  std::memcpy(&result, &proc, sizeof(result));
  return result;
}

using RegGetValueFn = LONG(WINAPI *)(HKEY, LPCWSTR, LPCWSTR, DWORD, LPDWORD, LPVOID, LPDWORD);

bool osPrefersDark() {
  HMODULE advapi32 = LoadLibraryW(L"advapi32.dll");
  if (advapi32 == nullptr)
    return false;
  const auto regGet = castProc<RegGetValueFn>(GetProcAddress(advapi32, "RegGetValueW"));
  if (regGet == nullptr) {
    FreeLibrary(advapi32);
    return false;
  }
  DWORD value = 1;
  DWORD size = sizeof(value);
  DWORD type = 0;
  const LONG status =
      regGet(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
             L"AppsUseLightTheme", RRF_RT_REG_DWORD, &type, &value, &size);
  FreeLibrary(advapi32);
  return status == ERROR_SUCCESS && value == 0;
}

bool osHighContrast() {
  HIGHCONTRASTW contrast{};
  contrast.cbSize = sizeof(contrast);
  return SystemParametersInfoW(SPI_GETHIGHCONTRAST, 0, &contrast, 0) != 0 &&
         (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

void enableDpiAwareness() {
  HMODULE user32 = GetModuleHandleW(L"user32.dll");
  if (user32 == nullptr)
    return;
  const auto setContext = castProc<SetDpiAwarenessFn>(
      GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
  if (setContext != nullptr)
    setContext(reinterpret_cast<void *>(static_cast<INT_PTR>(-4)));
}

UINT queryDpi(HWND window) {
  HMODULE user32 = GetModuleHandleW(L"user32.dll");
  if (user32 != nullptr) {
    const auto getDpi =
        castProc<GetDpiForWindowFn>(GetProcAddress(user32, "GetDpiForWindow"));
    if (getDpi != nullptr)
      return getDpi(window);
  }
  return 96;
}

int scale(int value, int dpi) { return MulDiv(value, dpi, 96); }

RECT scaleRect(const RECT &source, int dpi) {
  return {scale(source.left, dpi), scale(source.top, dpi), scale(source.right, dpi),
          scale(source.bottom, dpi)};
}

std::wstring widen(const std::string &value) {
  if (value.empty())
    return std::wstring();
  const int length =
      MultiByteToWideChar(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), nullptr, 0);
  if (length <= 0)
    return std::wstring();
  std::wstring result(static_cast<size_t>(length), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), &result[0], length);
  return result;
}

std::string narrow(const std::wstring &value) {
  if (value.empty())
    return std::string();
  const int length = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()),
                                         nullptr, 0, nullptr, nullptr);
  if (length <= 0)
    return std::string();
  std::string result(static_cast<size_t>(length), '\0');
  WideCharToMultiByte(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), &result[0], length,
                      nullptr, nullptr);
  return result;
}

std::wstring statusMeaningTooltip() {
  std::wostringstream text;
  for (int i = 0; i < 4; ++i) {
    const auto status = static_cast<ov::panel::FeatureStatus>(i);
    text << widen(ov::panel::statusLabel(status)) << L": "
         << widen(ov::panel::statusMeaning(status)) << L"\n";
  }
  return text.str();
}

std::wstring limitationTooltip() {
  std::wostringstream text;
  for (const std::string &line : ov::panel::limitationText())
    text << L"- " << widen(line) << L"\n";
  return text.str();
}

std::wstring windowText(HWND control) {
  const int length = GetWindowTextLengthW(control);
  if (length <= 0)
    return std::wstring();
  std::wstring result(static_cast<size_t>(length), L'\0');
  GetWindowTextW(control, &result[0], length + 1);
  return result;
}

std::wstring statusLine(const ov::panel::StatusCounts &counts) {
  std::wostringstream line;
  line << widen(ov::panel::statusLabel(ov::panel::FeatureStatus::Implemented)) << L" "
       << counts.implemented << L"  |  "
       << widen(ov::panel::statusLabel(ov::panel::FeatureStatus::Approximated)) << L" "
       << counts.approximated << L"  |  "
       << widen(ov::panel::statusLabel(ov::panel::FeatureStatus::Unsupported)) << L" "
       << counts.unsupported << L"  |  "
       << widen(ov::panel::statusLabel(ov::panel::FeatureStatus::HardwareOnly)) << L" "
       << counts.hardwareOnly;
  return line.str();
}

Binding &addBinding(AppState &state, int tab, int col, BindingKind kind, const wchar_t *label,
                    const wchar_t *tooltip) {
  Binding binding;
  binding.tab = tab;
  binding.col = col;
  binding.row = state.nextRow[tab][col]++;
  binding.kind = kind;
  binding.label = label;
  binding.tooltip = tooltip == nullptr ? L"" : tooltip;
  state.bindings.push_back(binding);
  return state.bindings.back();
}

void addText(AppState &state, int tab, const wchar_t *label, std::string *value,
             const wchar_t *tooltip, int col = 0, int width = 290) {
  Binding &binding = addBinding(state, tab, col, BindingKind::Text, label, tooltip);
  binding.text = value;
  binding.width = width;
}

void addNumber(AppState &state, int tab, const wchar_t *label, int *value, int min, int max,
               const wchar_t *tooltip, int col = 0) {
  Binding &binding = addBinding(state, tab, col, BindingKind::Number, label, tooltip);
  binding.number = value;
  binding.minValue = min;
  binding.maxValue = max;
}

void addChoice(AppState &state, int tab, const wchar_t *label, int *value,
               std::vector<std::wstring> choices, const wchar_t *tooltip, int col = 0) {
  Binding &binding = addBinding(state, tab, col, BindingKind::Choice, label, tooltip);
  binding.number = value;
  binding.choices = choices;
}

void addBool(AppState &state, int tab, const wchar_t *label, int *value,
             const wchar_t *tooltip, int col = 0) {
  addChoice(state, tab, label, value, {L"Off", L"On"}, tooltip, col);
}

void addStatic(AppState &state, int tab, const std::wstring &label, const std::wstring &value,
               int col = 0, const std::wstring &tooltip = L"") {
  Binding &binding = addBinding(state, tab, col, BindingKind::Static, label.c_str(), nullptr);
  binding.staticValue = value;
  binding.tooltip = tooltip;
}

void populateBindings(AppState &state) {
  ov::panel::Settings &s = state.settings;
  addText(state, 0, L"Target executable", &s.targetExecutable,
          L"Legacy application to launch with the wrapper. Stored in the profile only.");
  addText(state, 0, L"Wrapper DLL path", &s.dllPath,
          L"Directory containing the wrapper DLLs. This panel does not inject them.");
  addText(state, 0, L"Profile path", &s.profilePath,
          L"Per-game profile location. No files are created here unless you save.");
  addText(state, 0, L"Config file", &s.configPath,
          L"INI file used by Save and Load. The public C ABI config API performs I/O.");
  addText(state, 0, L"DXVK DLL directory", &s.dxvkDirectory,
          L"Your own prebuilt DXVK DLLs; saved as [dxvk] directory. The panel never loads, "
          L"copies or launches them. OV_DXVK_DIR overrides this value.");
  addChoice(state, 0, L"Logging level", &s.logLevel,
            {L"Off", L"Info", L"Warn", L"Verbose"}, L"Recorded logging level; not a runtime flag.");
  addChoice(state, 0, L"Renderer", &s.renderer, {L"Software", L"Legacy (no runtime effect)"},
            L"The Vulkan runtime can inspect devices, but it is not a rendering backend. "
            L"Software remains selected; this renderer field is a legacy preference only.");
  addNumber(state, 0, L"Scaling (%)", &s.scaling, 50, 400, L"Allowed range: 50-400 percent.");
  addChoice(state, 0, L"Display mode", &s.fullscreen, {L"Windowed", L"Fullscreen"},
            L"Profile preference only; this UI does not change a display mode.");
  addChoice(state, 0, L"Theme", &s.theme, {L"Light", L"Dark", L"Follow OS"},
            L"Color scheme for the panel chrome. Follow OS uses the Windows light/dark "
            L"preference and high-contrast setting.");
  addChoice(state, 0, L"VSync behavior", &s.vsync, {L"Off", L"On", L"Adaptive"},
            L"Recorded preference. No scanout or present-timing validation is performed.");

  addStatic(state, 0, L"Adapter", L"Adapter 0: fixed software identity", 1);
  addStatic(state, 0, L"Adapter caps", L"CPU mirror only; no driver or monitor query", 1);
  addStatic(state, 0, L"Preview", L"Schematic layout, not rendered output", 1);
  addStatic(state, 0, L"Runtime check", L"Not performed by this control panel", 1);
  addStatic(state, 0, L"Inventory",
            widen(std::string(ov::panel::statusLabel(ov::panel::FeatureStatus::Implemented))),
            1);

  addStatic(state, 1, L"Surface path", L"Software mirror; blits are CPU-side", 0);
  addStatic(state, 1, L"Display modes", L"Fixed 640x480 / 800x600 / 1024x768", 0);
  addStatic(state, 1, L"Monitor", L"No GDI surface, scanout or monitor handle", 0);
  addStatic(state, 1, L"Overlays", L"State tracked; not composited", 0);
  for (const ov::panel::StatusCounts &row : ov::panel::statusMatrix()) {
    if (std::string(row.area) == "DirectDraw")
      addStatic(state, 1, L"Source status", statusLine(row), 1, statusMeaningTooltip());
  }

  addChoice(state, 2, L"Texture filtering", &s.textureFilter, {L"Nearest", L"Bilinear"},
            L"Software rasterizer filter recorded in the profile.");
  addNumber(state, 2, L"Anisotropy", &s.anisotropy, 1, 16,
            L"Recorded only; no hardware sampler validation.");
  addNumber(state, 2, L"MSAA samples", &s.msaa, 0, 4,
            L"Recorded only; the shims do not perform hardware multisampling.");
  addChoice(state, 2, L"D3D9 back buffer", &s.d3d9BackBufferMirror,
            {L"Off", L"CPU-mirror snapshot"},
            L"GetBackBuffer always returns a CPU-mirror snapshot: swap chain 0, buffer 0, "
            L"D3DFMT_UNKNOWN only.");
  addStatic(state, 2, L"D3D7", L"Fixed software device list; zeroed caps prefix", 1);
  addStatic(state, 2, L"D3D8", L"One fixed 640x480@60 mode; no driver query", 1);
  addStatic(state, 2, L"D3D9", L"Back-buffer view is a CPU mirror, not WSI", 1);
  for (const ov::panel::StatusCounts &row : ov::panel::statusMatrix()) {
    const std::string area(row.area);
    if (area == "Direct3D 7" || area == "Direct3D 8" || area == "Direct3D 9")
      addStatic(state, 2, L"Source status", statusLine(row), 1, statusMeaningTooltip());
  }

  addStatic(state, 3, L"D3D11 exception", L"0 (zero-only); no flags accepted", 0);
  addNumber(state, 3, L"D3D12 increment", &s.d3d12DescriptorIncrement, 1, 255,
            L"Shim token stride only, not a driver descriptor increment.");
  addBool(state, 3, L"D3D12 CPU heaps", &s.d3d12CpuDescriptorHeaps,
          L"Descriptor heaps are CPU token heaps; no GPU-visible descriptors.");
  addStatic(state, 3, L"Output shims", L"D3D8-D3D12 are software/CPU shims", 1);
  addStatic(state, 3, L"SetName", L"Stub on D3D12 objects", 1);
  addStatic(state, 3, L"Descriptor handles", L"Shim values, not driver handles", 1);
  for (const ov::panel::StatusCounts &row : ov::panel::statusMatrix()) {
    const std::string area(row.area);
    if (area == "Direct3D 10" || area == "Direct3D 11" || area == "Direct3D 12")
      addStatic(state, 3, L"Source status", statusLine(row), 1, statusMeaningTooltip());
  }

  addStatic(state, 4, L"Glide ABI", L"2.x-shaped signatures", 0);
  addBool(state, 4, L"LFB mirror", &s.glideLfbMirror,
          L"CPU mirror only; front/back reads alias the current target.", 0);
  addStatic(state, 4, L"Frame buffer", L"No hardware-visible LFB", 1);
  addStatic(state, 4, L"Readback", L"ARGB8888 rows from the CPU mirror only", 1);
  for (const ov::panel::StatusCounts &row : ov::panel::statusMatrix()) {
    if (std::string(row.area) == "Glide")
      addStatic(state, 4, L"Source status", statusLine(row), 1, statusMeaningTooltip());
  }

  addStatic(state, 5, L"Wrapper version", widen(ov_version()), 0);
  addStatic(state, 5, L"Windows runtime", L"Not validated here; no native run in this tree", 0);
  addStatic(state, 5, L"Hardware / WSI", L"Vulkan discovery only; no GPU or WSI rendering validation", 0);
  addStatic(state, 5, L"Export gate", L"PE inspection only", 0);
  addStatic(state, 5, L"Config I/O", L"Public ov_config_* C ABI", 0);
  addStatic(state, 5, L"Parity", L"No dgVoodoo2 equivalence claim", 1);
  for (const ov::panel::StatusCounts &row : ov::panel::statusMatrix()) {
    addStatic(state, 5, widen(row.area), statusLine(row), 1, statusMeaningTooltip());
  }
  addStatic(state, 5, L"Total", statusLine(ov::panel::statusTotal()), 1);

  addStatic(state, 6, L"Project", L"OpenVoodoo Control Panel", 0);
  addStatic(state, 6, L"Provenance", L"Clean-room original UI; no upstream assets copied", 0);
  addStatic(state, 6, L"Source of statuses", L"docs/FEATURE_MATRIX.md counts table", 0);
  addStatic(state, 6, L"Scope", L"UI and profile front end only", 0);
  addStatic(state, 6, L"Toolkit", L"Win32 + C++17 standard library; no Qt", 1);
  addStatic(state, 6, L"Claim", L"Source/ABI inventory, not dgVoodoo2 parity", 1);
  addStatic(state, 6, L"Limitations", L"Full limitation copy in Diagnostics and its tooltip", 1,
            limitationTooltip());
}

void rebuildBrushes(AppState &state) {
  if (state.backgroundBrush != nullptr)
    DeleteObject(state.backgroundBrush);
  if (state.panelBrush != nullptr)
    DeleteObject(state.panelBrush);
  if (state.fieldBrush != nullptr)
    DeleteObject(state.fieldBrush);
  if (state.warningBrush != nullptr)
    DeleteObject(state.warningBrush);
  const Palette colors = palette(state.effectiveTheme == 1, state.highContrast);
  state.backgroundBrush = CreateSolidBrush(colors.background);
  state.panelBrush = CreateSolidBrush(colors.panel);
  state.fieldBrush = CreateSolidBrush(colors.field);
  state.warningBrush = CreateSolidBrush(colors.warning);
}

void refreshTheme(HWND window, AppState &state) {
  state.highContrast = osHighContrast();
  const bool dark = state.settings.theme == 1 ||
                    (state.settings.theme == 2 && osPrefersDark());
  state.effectiveTheme = dark ? 1 : 0;
  rebuildBrushes(state);
  if (window != nullptr)
    InvalidateRect(window, nullptr, TRUE);
}

void addTooltip(HWND owner, HWND tooltip, HWND control, const std::wstring &text) {
  if (tooltip == nullptr || text.empty())
    return;
  TOOLINFOW tool{};
  tool.cbSize = sizeof(tool);
  tool.uFlags = TTF_SUBCLASS;
  tool.hwnd = owner;
  tool.uId = reinterpret_cast<UINT_PTR>(control);
  tool.lpszText = const_cast<wchar_t *>(text.c_str());
  SendMessageW(tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
}

void createControls(HWND window, AppState &state) {
  HINSTANCE instance = GetModuleHandleW(nullptr);
  for (int i = 0; i < kTabCount; ++i) {
    HWND button = CreateWindowExW(0, L"BUTTON", kTabLabels[i],
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
                                  window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdTabBase + i)),
                                  instance, nullptr);
    state.tabButtons.push_back(button);
  }

  for (Binding &binding : state.bindings) {
    const DWORD labelStyle = WS_CHILD | WS_VISIBLE | SS_LEFT;
    binding.labelWindow = CreateWindowExW(0, L"STATIC", binding.label.c_str(), labelStyle, 0, 0, 0,
                                          0, window, nullptr, instance, nullptr);
    const DWORD commonStyle = WS_CHILD | WS_VISIBLE | WS_TABSTOP;
    switch (binding.kind) {
    case BindingKind::Text:
      binding.control = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                        commonStyle | ES_AUTOHSCROLL, 0, 0, 0, 0, window, nullptr,
                                        instance, nullptr);
      break;
    case BindingKind::Number:
      binding.control = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                        commonStyle | ES_AUTOHSCROLL | ES_NUMBER, 0, 0, 0, 0,
                                        window, nullptr, instance, nullptr);
      break;
    case BindingKind::Choice:
    case BindingKind::Bool:
      binding.control = CreateWindowExW(0, L"COMBOBOX", nullptr,
                                        commonStyle | CBS_DROPDOWNLIST | CBS_HASSTRINGS, 0, 0, 0, 0,
                                        window, nullptr, instance, nullptr);
      for (const std::wstring &choice : binding.choices)
        SendMessageW(binding.control, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(choice.c_str()));
      break;
    case BindingKind::Static:
      binding.control = CreateWindowExW(0, L"STATIC", binding.staticValue.c_str(),
                                        WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 0, 0, window, nullptr,
                                        instance, nullptr);
      break;
    }
    addTooltip(window, state.tooltip, binding.control, binding.tooltip);
  }
  for (HWND button : state.tabButtons) {
    const int index = static_cast<int>(GetDlgCtrlID(button)) - kIdTabBase;
    addTooltip(window, state.tooltip, button, index >= 0 && index < kTabCount
                                                  ? std::wstring(kTabLabels[index]) + L" tab"
                                                  : L"Tab");
  }
}

void layoutControls(HWND window, AppState &state) {
  int x = scale(8, state.dpi);
  const int y = scale(8, state.dpi);
  const int height = scale(28, state.dpi);
  for (int i = 0; i < kTabCount; ++i) {
    const int width = scale(kTabWidths[i], state.dpi);
    SetWindowPos(state.tabButtons[i], nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    x += width + scale(2, state.dpi);
  }

  for (const Binding &binding : state.bindings) {
    const int labelX = scale(20 + binding.col * 350, state.dpi);
    const int fieldX = scale(160 + binding.col * 350, state.dpi);
    const int rowY = scale(60 + binding.row * 30, state.dpi);
    SetWindowPos(binding.labelWindow, nullptr, labelX, rowY, scale(134, state.dpi),
                 scale(22, state.dpi), SWP_NOZORDER | SWP_NOACTIVATE);
    const int comboHeight = binding.kind == BindingKind::Choice || binding.kind == BindingKind::Bool
                                ? scale(180, state.dpi)
                                : scale(22, state.dpi);
    SetWindowPos(binding.control, nullptr, fieldX, rowY, scale(binding.width, state.dpi),
                 comboHeight, SWP_NOZORDER | SWP_NOACTIVATE);
    const BOOL visible = binding.tab == state.activeTab ? TRUE : FALSE;
    ShowWindow(binding.labelWindow, visible);
    ShowWindow(binding.control, visible);
  }
  InvalidateRect(window, nullptr, TRUE);
}

std::vector<std::wstring> readControls(AppState &state) {
  std::vector<std::wstring> warnings;
  for (Binding &binding : state.bindings) {
    switch (binding.kind) {
    case BindingKind::Text: {
      if (binding.text != nullptr)
        *binding.text = narrow(windowText(binding.control));
      break;
    }
    case BindingKind::Number: {
      if (binding.number == nullptr)
        break;
      const std::wstring text = windowText(binding.control);
      char *end = nullptr;
      const std::string value = narrow(text);
      const long parsed = std::strtol(value.c_str(), &end, 10);
      if (end == value.c_str() || *end != '\0' || parsed < binding.minValue ||
          parsed > binding.maxValue) {
        warnings.push_back(binding.label + L": enter a value from " +
                           std::to_wstring(binding.minValue) + L" to " +
                           std::to_wstring(binding.maxValue) + L".");
      } else {
        *binding.number = static_cast<int>(parsed);
      }
      break;
    }
    case BindingKind::Choice: {
      if (binding.number != nullptr) {
        const int selected = static_cast<int>(SendMessageW(binding.control, CB_GETCURSEL, 0, 0));
        if (selected >= 0 && selected < static_cast<int>(binding.choices.size()))
          *binding.number = selected;
      }
      break;
    }
    case BindingKind::Bool: {
      if (binding.flag != nullptr)
        *binding.flag = SendMessageW(binding.control, CB_GETCURSEL, 0, 0) == 1;
      break;
    }
    case BindingKind::Static:
      break;
    }
  }
  return warnings;
}

void writeControls(AppState &state) {
  for (Binding &binding : state.bindings) {
    switch (binding.kind) {
    case BindingKind::Text:
      if (binding.text != nullptr)
        SetWindowTextW(binding.control, widen(*binding.text).c_str());
      break;
    case BindingKind::Number:
      if (binding.number != nullptr)
        SetWindowTextW(binding.control, std::to_wstring(*binding.number).c_str());
      break;
    case BindingKind::Choice:
      if (binding.number != nullptr)
        SendMessageW(binding.control, CB_SETCURSEL, static_cast<WPARAM>(*binding.number), 0);
      break;
    case BindingKind::Bool:
      if (binding.flag != nullptr)
        SendMessageW(binding.control, CB_SETCURSEL, *binding.flag ? 1 : 0, 0);
      break;
    case BindingKind::Static:
      break;
    }
  }
}

std::vector<std::wstring> convertMessages(const std::vector<std::string> &messages) {
  std::vector<std::wstring> result;
  for (const std::string &message : messages)
    result.push_back(widen(message));
  return result;
}

void setActiveTab(HWND window, AppState &state, int tab) {
  if (tab < 0 || tab >= kTabCount || tab == state.activeTab)
    return;
  state.activeTab = tab;
  layoutControls(window, state);
  for (HWND button : state.tabButtons)
    InvalidateRect(button, nullptr, TRUE);
}

void drawText(HDC hdc, const std::wstring &text, const RECT &rect, COLORREF color, UINT flags) {
  SetTextColor(hdc, color);
  SetBkMode(hdc, TRANSPARENT);
  DrawTextW(hdc, text.c_str(), static_cast<int>(text.size()), const_cast<RECT *>(&rect), flags);
}

void drawGroups(HDC hdc, const AppState &state) {
  struct Group {
    int tab;
    RECT rect;
    const wchar_t *title;
  };
  static const Group groups[] = {
      {0, {12, 44, 690, 344}, L"Profile / renderer"},
      {0, {12, 352, 690, 480}, L"Adapter and notes"},
      {1, {12, 44, 690, 300}, L"DirectDraw state"},
      {1, {12, 308, 690, 480}, L"Source inventory"},
      {2, {12, 44, 690, 210}, L"Graphics options"},
      {2, {12, 218, 690, 480}, L"API notes and source inventory"},
      {3, {12, 44, 690, 210}, L"Modern shim options"},
      {3, {12, 218, 690, 480}, L"Limits and source inventory"},
      {4, {12, 44, 690, 210}, L"Glide 2.x-shaped ABI"},
      {4, {12, 218, 690, 480}, L"Limits and source inventory"},
      {5, {12, 44, 690, 480}, L"Diagnostics"},
      {6, {12, 44, 690, 300}, L"About this panel"},
  };
  const Palette colors = palette(state.effectiveTheme == 1, state.highContrast);
  HPEN pen = CreatePen(PS_SOLID, 1, colors.border);
  const HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, pen));
  for (const Group &group : groups) {
    if (group.tab != state.activeTab)
      continue;
    const RECT rect = scaleRect(group.rect, state.dpi);
    FillRect(hdc, &rect, state.panelBrush);
    Rectangle(hdc, rect.left, rect.top, rect.right, rect.bottom);
    RECT title{rect.left + scale(8, state.dpi), rect.top + scale(4, state.dpi),
               rect.right - scale(8, state.dpi), rect.top + scale(22, state.dpi)};
    drawText(hdc, group.title, title, colors.muted, DT_LEFT | DT_SINGLELINE);
  }
  SelectObject(hdc, oldPen);
  DeleteObject(pen);
}

void drawPreview(HDC hdc, const AppState &state) {
  const Palette colors = palette(state.effectiveTheme == 1, state.highContrast);
  const RECT preview = scaleRect({706, 44, 1000, 330}, state.dpi);
  FillRect(hdc, &preview, state.panelBrush);
  HPEN pen = CreatePen(PS_SOLID, 1, colors.border);
  HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, pen));
  Rectangle(hdc, preview.left, preview.top, preview.right, preview.bottom);

  const int tile = scale(20, state.dpi);
  const int top = preview.top + scale(30, state.dpi);
  const int bottom = preview.bottom - scale(112, state.dpi);
  for (int y = top, row = 0; y < bottom; y += tile, ++row) {
    for (int x = preview.left + scale(8, state.dpi), column = 0;
         x < preview.right - scale(8, state.dpi); x += tile, ++column) {
      if (((row + column) & 1) == 0)
        continue;
      RECT cell{x, y, x + tile, y + tile};
      FillRect(hdc, &cell, state.fieldBrush);
    }
  }

  HPEN accent = CreatePen(PS_SOLID, scale(2, state.dpi), colors.accent);
  SelectObject(hdc, accent);
  const POINT triangle[] = {{preview.left + scale(90, state.dpi), bottom - scale(20, state.dpi)},
                            {preview.right - scale(90, state.dpi), bottom - scale(20, state.dpi)},
                            {preview.left + (preview.right - preview.left) / 2,
                             top + scale(20, state.dpi)}};
  MoveToEx(hdc, triangle[0].x, triangle[0].y, nullptr);
  LineTo(hdc, triangle[1].x, triangle[1].y);
  LineTo(hdc, triangle[2].x, triangle[2].y);
  LineTo(hdc, triangle[0].x, triangle[0].y);
  SelectObject(hdc, oldPen);
  DeleteObject(accent);
  DeleteObject(pen);

  std::wostringstream details;
  details << L"Preview: schematic only\n"
          << L"Renderer: "
          << (state.settings.renderer == 1 ? L"Legacy (no runtime effect)" : L"Software") << L"\n"
          << L"Scaling: " << state.settings.scaling << L"%   Filter: "
          << (state.settings.textureFilter == 1 ? L"bilinear" : L"nearest") << L"\n"
          << L"Mode: "
          << (state.settings.fullscreen != 0 ? L"fullscreen" : L"windowed")
          << L"   VSync: " << state.settings.vsync << L"\n"
          << L"No rendered frame or GPU evidence";
  RECT text{preview.left + scale(10, state.dpi), preview.bottom - scale(106, state.dpi),
            preview.right - scale(10, state.dpi), preview.bottom - scale(10, state.dpi)};
  drawText(hdc, details.str(), text, colors.text, DT_LEFT | DT_WORDBREAK);
}

void drawWarnings(HDC hdc, const AppState &state) {
  const Palette colors = palette(state.effectiveTheme == 1, state.highContrast);
  const RECT area = scaleRect({12, 468, 1000, 690}, state.dpi);
  FillRect(hdc, &area, state.warningBrush);
  HPEN pen = CreatePen(PS_SOLID, 1, colors.border);
  const HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, pen));
  Rectangle(hdc, area.left, area.top, area.right, area.bottom);
  SelectObject(hdc, oldPen);
  DeleteObject(pen);

  RECT header{area.left + scale(10, state.dpi), area.top + scale(8, state.dpi),
              area.right - scale(10, state.dpi), area.top + scale(28, state.dpi)};
  drawText(hdc, L"Status and limitations", header, colors.warningText, DT_LEFT | DT_SINGLELINE);

  std::wostringstream status;
  if (!state.status.empty())
    status << state.status << L"\n";
  for (const std::wstring &notice : state.notices)
    status << L"! " << notice << L"\n";
  RECT statusRect{header.left, area.top + scale(30, state.dpi), header.right,
                  area.top + scale(66, state.dpi)};
  drawText(hdc, status.str(), statusRect,
           state.notices.empty() ? colors.text : colors.warningText,
           DT_LEFT | DT_TOP | DT_WORDBREAK);

  HFONT smallFont = CreateFontW(-scale(11, state.dpi), 0, 0, 0, FW_NORMAL, 0, 0, 0,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, nullptr);
  const HFONT oldFont = static_cast<HFONT>(SelectObject(hdc, smallFont));
  const std::vector<std::string> limits = ov::panel::limitationText();
  constexpr int columns = 3;
  const int perColumn = (static_cast<int>(limits.size()) + columns - 1) / columns;
  const int columnWidth = (area.right - area.left - scale(20, state.dpi)) / columns;
  for (int column = 0; column < columns; ++column) {
    std::wostringstream lines;
    for (int i = column * perColumn;
         i < static_cast<int>(limits.size()) && i < (column + 1) * perColumn; ++i)
      lines << L"- " << widen(limits[i]) << L"\n";
    RECT cell{area.left + scale(10, state.dpi) + column * columnWidth,
              area.top + scale(68, state.dpi),
              area.left + scale(10, state.dpi) + (column + 1) * columnWidth - scale(6, state.dpi),
              area.bottom - scale(8, state.dpi)};
    drawText(hdc, lines.str(), cell, colors.text, DT_LEFT | DT_TOP | DT_WORDBREAK);
  }
  SelectObject(hdc, oldFont);
  DeleteObject(smallFont);
}

void paint(HWND window, AppState &state) {
  PAINTSTRUCT paintInfo{};
  const HDC hdc = BeginPaint(window, &paintInfo);
  FillRect(hdc, &paintInfo.rcPaint, state.backgroundBrush);
  drawGroups(hdc, state);
  drawPreview(hdc, state);
  drawWarnings(hdc, state);
  EndPaint(window, &paintInfo);
}

void drawTab(const DRAWITEMSTRUCT &item, const AppState &state) {
  const int index = static_cast<int>(item.CtlID) - kIdTabBase;
  if (index < 0 || index >= kTabCount)
    return;
  const Palette colors = palette(state.effectiveTheme == 1, state.highContrast);
  const bool active = index == state.activeTab;
  const HBRUSH brush = active ? state.fieldBrush : state.panelBrush;
  FillRect(item.hDC, &item.rcItem, brush);
  HPEN pen = CreatePen(PS_SOLID, 1, active ? colors.accent : colors.border);
  const HPEN oldPen = static_cast<HPEN>(SelectObject(item.hDC, pen));
  Rectangle(item.hDC, item.rcItem.left, item.rcItem.top, item.rcItem.right, item.rcItem.bottom);
  SelectObject(item.hDC, oldPen);
  DeleteObject(pen);
  RECT text = item.rcItem;
  drawText(item.hDC, kTabLabels[index], text, active ? colors.accentText : colors.text,
           DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  if ((item.itemState & ODS_FOCUS) != 0)
    DrawFocusRect(item.hDC, &item.rcItem);
}

LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
  AppState *state = reinterpret_cast<AppState *>(GetWindowLongPtrW(window, GWLP_USERDATA));
  switch (message) {
  case WM_CREATE: {
    auto *create = reinterpret_cast<CREATESTRUCTW *>(lParam);
    state = static_cast<AppState *>(create->lpCreateParams);
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
    state->dpi = static_cast<int>(queryDpi(window));
    state->tooltip = CreateWindowExW(0, TOOLTIPS_CLASSW, nullptr,
                                     WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, CW_USEDEFAULT,
                                     CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, window, nullptr,
                                     GetModuleHandleW(nullptr), nullptr);
    SendMessageW(state->tooltip, TTM_SETDELAYTIME, TTDT_INITIAL, 250);
    SendMessageW(state->tooltip, TTM_SETDELAYTIME, TTDT_AUTOPOP, 8000);
    refreshTheme(window, *state);
    populateBindings(*state);
    createControls(window, *state);
    writeControls(*state);
    layoutControls(window, *state);
    state->status = L"Ready. Profiles are recorded here; no backend is started by this UI.";
    return 0;
  }
  case WM_COMMAND: {
    if (state == nullptr)
      break;
    const int command = LOWORD(wParam);
    if (command >= kIdTabBase && command < kIdTabBase + kTabCount &&
        HIWORD(wParam) == BN_CLICKED) {
      setActiveTab(window, *state, command - kIdTabBase);
      return 0;
    }
    if (command == kIdNextTab || command == kIdPrevTab) {
      const int step = command == kIdNextTab ? 1 : kTabCount - 1;
      setActiveTab(window, *state, (state->activeTab + step) % kTabCount);
      return 0;
    }
    if (HIWORD(wParam) == CBN_SELCHANGE) {
      state->notices = readControls(*state);
      refreshTheme(window, *state);
      return 0;
    }
    if (command == kIdSave || command == kIdLoad || command == kIdDefaults) {
      state->notices = readControls(*state);
      if (command == kIdSave) {
        std::vector<std::string> errors;
        const std::string path = state->settings.configPath;
        if (ov::panel::saveSettings(path, state->settings, &errors)) {
          state->status = L"Saved configuration: " + widen(path);
          state->notices.clear();
        } else {
          state->status = L"Configuration was not saved; details below.";
          state->notices = convertMessages(errors);
        }
      } else if (command == kIdLoad) {
        const std::string path = state->settings.configPath;
        ov::panel::Settings loaded;
        std::vector<std::string> warnings;
        if (ov::panel::loadSettings(path, &loaded, &warnings)) {
          state->settings = loaded;
          state->notices = convertMessages(warnings);
          state->status = L"Loaded configuration: " + widen(path);
          writeControls(*state);
          refreshTheme(window, *state);
          layoutControls(window, *state);
        } else {
          state->status = L"Configuration could not be read: " + widen(path);
        }
      } else {
        const std::string path = state->settings.configPath;
        state->settings = ov::panel::defaultSettings();
        state->settings.configPath = path;
        state->status = L"Defaults restored. Save to write the profile.";
        writeControls(*state);
        refreshTheme(window, *state);
        layoutControls(window, *state);
      }
      InvalidateRect(window, nullptr, TRUE);
      return 0;
    }
    break;
  }
  case WM_DRAWITEM:
    if (state != nullptr)
      drawTab(*reinterpret_cast<DRAWITEMSTRUCT *>(lParam), *state);
    return TRUE;
  case WM_CTLCOLORSTATIC:
  case WM_CTLCOLORBTN:
    if (state == nullptr)
      break;
    SetTextColor(reinterpret_cast<HDC>(wParam),
                 palette(state->effectiveTheme == 1, state->highContrast).text);
    SetBkMode(reinterpret_cast<HDC>(wParam), TRANSPARENT);
    return reinterpret_cast<LRESULT>(GetStockObject(NULL_BRUSH));
  case WM_CTLCOLOREDIT:
    if (state == nullptr)
      break;
    SetTextColor(reinterpret_cast<HDC>(wParam),
                 palette(state->effectiveTheme == 1, state->highContrast).text);
    SetBkColor(reinterpret_cast<HDC>(wParam),
               palette(state->effectiveTheme == 1, state->highContrast).field);
    return reinterpret_cast<LRESULT>(state->fieldBrush);
  case WM_SETTINGCHANGE:
  case kWmThemeChanged:
    if (state != nullptr)
      refreshTheme(window, *state);
    return 0;
  case WM_DPICHANGED:
    if (state != nullptr) {
      state->dpi = LOWORD(wParam);
      layoutControls(window, *state);
      const auto *suggested = reinterpret_cast<const RECT *>(lParam);
      SetWindowPos(window, nullptr, suggested->left, suggested->top,
                   suggested->right - suggested->left, suggested->bottom - suggested->top,
                   SWP_NOZORDER | SWP_NOACTIVATE);
    }
    return 0;
  case WM_PAINT:
    if (state != nullptr)
      paint(window, *state);
    return 0;
  case WM_NCDESTROY:
    if (state != nullptr) {
      if (state->backgroundBrush != nullptr)
        DeleteObject(state->backgroundBrush);
      if (state->panelBrush != nullptr)
        DeleteObject(state->panelBrush);
      if (state->fieldBrush != nullptr)
        DeleteObject(state->fieldBrush);
      if (state->warningBrush != nullptr)
        DeleteObject(state->warningBrush);
      SetWindowLongPtrW(window, GWLP_USERDATA, 0);
    }
    return 0;
  default:
    break;
  }
  return DefWindowProcW(window, message, wParam, lParam);
}

struct ButtonSpec {
  int id;
  const wchar_t *label;
  int x;
  int width;
};

} // namespace

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int showCommand) {
  enableDpiAwareness();
  INITCOMMONCONTROLSEX controls{};
  controls.dwSize = sizeof(controls);
  controls.dwICC = ICC_STANDARD_CLASSES | ICC_TAB_CLASSES;
  InitCommonControlsEx(&controls);

  WNDCLASSW windowClass{};
  windowClass.lpfnWndProc = windowProc;
  windowClass.hInstance = instance;
  windowClass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
  windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
  windowClass.lpszClassName = L"OpenVoodooControlPanel";
  if (RegisterClassW(&windowClass) == 0)
    return 1;

  auto state = std::make_unique<AppState>();
  HWND window = CreateWindowExW(WS_EX_CONTROLPARENT | WS_EX_CLIENTEDGE, windowClass.lpszClassName,
                                L"OpenVoodoo Control Panel", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                                CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, nullptr, nullptr,
                                instance, state.get());
  if (window == nullptr)
    return 1;
  state->dpi = static_cast<int>(queryDpi(window));
  SetWindowPos(window, nullptr, 80, 80, scale(1024, state->dpi), scale(700, state->dpi),
               SWP_NOZORDER | SWP_NOACTIVATE);

  ACCEL accelerators[] = {
      {FCONTROL | FVIRTKEY, VK_TAB, static_cast<WORD>(kIdNextTab)},
      {FCONTROL | FSHIFT | FVIRTKEY, VK_TAB, static_cast<WORD>(kIdPrevTab)}};
  HACCEL acceleratorTable = CreateAcceleratorTableW(accelerators, 2);

  const ButtonSpec buttons[] = {{kIdSave, L"Save config", 12, 110},
                                {kIdLoad, L"Load config", 128, 110},
                                {kIdDefaults, L"Restore defaults", 244, 140}};
  for (const ButtonSpec &button : buttons) {
    CreateWindowExW(0, L"BUTTON", button.label,
                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, scale(button.x, state->dpi),
                    scale(452, state->dpi), scale(button.width, state->dpi), scale(28, state->dpi),
                    window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(button.id)), instance,
                    nullptr);
  }

  ShowWindow(window, showCommand);
  UpdateWindow(window);

  MSG message{};
  while (GetMessageW(&message, nullptr, 0, 0) > 0) {
    if (TranslateAcceleratorW(window, acceleratorTable, &message) != 0)
      continue;
    if (IsDialogMessageW(window, &message) != 0)
      continue;
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }

  DestroyAcceleratorTable(acceleratorTable);
  return 0;
}
