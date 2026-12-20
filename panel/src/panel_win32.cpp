#include "ov/ov.h"
#include "ov/panel_core.h"

#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>

#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr int kTabCount = 3;
constexpr int kIdTabBase = 1000;
constexpr int kIdOk = 2000;
constexpr int kIdCancel = 2001;
constexpr int kIdApply = 2002;
constexpr int kIdAbout = 2003;
constexpr int kIdNextTab = 2004;
constexpr int kIdPrevTab = 2005;
constexpr int kIdBrowseTarget = 2010;
constexpr int kIdClearTarget = 2011;
constexpr int kIdOpenTarget = 2012;
constexpr int kIdLoadConfig = 2013;
constexpr int kIdAddTarget = 2014;
constexpr UINT kWmDpiChanged = 0x02e0;
constexpr UINT kWmThemeChanged = 0x031a;

const wchar_t *const kTabLabels[kTabCount] = {L"General", L"Glide", L"DirectX"};
const int kTabWidths[kTabCount] = {132, 112, 132};

enum class BindingKind { Text, Number, Choice, Bool, Static };

struct Binding {
  int tab = 0;
  BindingKind kind = BindingKind::Static;
  int row = 0;
  int col = 0;
  int group = 0;
  int width = 215;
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
  std::vector<HWND> profileButtons;
  std::vector<HWND> footerButtons;
  HWND profileCombo = nullptr;
  HWND tooltip = nullptr;
  int activeTab = 0;
  int dpi = 96;
  int nextRow[kTabCount][3] = {};
  std::wstring status;
  std::vector<std::wstring> notices;
  HBRUSH backgroundBrush = nullptr;
  HBRUSH panelBrush = nullptr;
  HBRUSH fieldBrush = nullptr;
  HBRUSH buttonBrush = nullptr;
  int effectiveTheme = 1;
  bool highContrast = false;
};

struct Palette {
  COLORREF background;
  COLORREF panel;
  COLORREF field;
  COLORREF button;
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
    return {GetSysColor(COLOR_WINDOW), GetSysColor(COLOR_3DFACE),
            GetSysColor(COLOR_WINDOW), GetSysColor(COLOR_3DFACE),
            GetSysColor(COLOR_WINDOWFRAME), GetSysColor(COLOR_WINDOWTEXT),
            GetSysColor(COLOR_GRAYTEXT), GetSysColor(COLOR_HIGHLIGHT),
            GetSysColor(COLOR_HIGHLIGHTTEXT), GetSysColor(COLOR_3DFACE),
            GetSysColor(COLOR_WINDOWTEXT)};
  }
  if (dark) {
    // Keep the canvas, group panels, fields and buttons at distinct luminance levels.
    return {RGB(12, 17, 24), RGB(22, 30, 41), RGB(31, 43, 58), RGB(42, 56, 73),
            RGB(91, 109, 130), RGB(242, 246, 251), RGB(194, 205, 218),
            RGB(95, 174, 226), RGB(8, 16, 25), RGB(64, 48, 29), RGB(255, 220, 167)};
  }
  return {RGB(239, 242, 246), RGB(255, 255, 255), RGB(255, 255, 255),
          RGB(246, 248, 251), RGB(119, 132, 148), RGB(24, 31, 40),
          RGB(74, 86, 101), RGB(31, 100, 171), RGB(255, 255, 255),
          RGB(255, 246, 221), RGB(94, 64, 18)};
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
  text << L"I = Implemented; A = Approximated; U = Unsupported; H = Hardware-only.\n\n";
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
  std::wstring result(static_cast<size_t>(length) + 1, L'\0');
  const int copied = GetWindowTextW(control, &result[0], length + 1);
  if (copied <= 0)
    return std::wstring();
  result.resize(static_cast<size_t>(copied));
  return result;
}

std::wstring statusLine(const ov::panel::StatusCounts &counts) {
  std::wostringstream line;
  line << L"I " << counts.implemented << L"  A " << counts.approximated
       << L"  U " << counts.unsupported << L"  H " << counts.hardwareOnly;
  return line.str();
}

Binding &addBinding(AppState &state, int tab, int col, BindingKind kind, const wchar_t *label,
                    const wchar_t *tooltip) {
  Binding binding;
  binding.tab = tab;
  binding.col = col;
  binding.row = tab >= 0 ? state.nextRow[tab][col]++ : 0;
  binding.kind = kind;
  binding.label = label;
  binding.tooltip = tooltip == nullptr ? L"" : tooltip;
  state.bindings.push_back(binding);
  return state.bindings.back();
}

void addText(AppState &state, int tab, const wchar_t *label, std::string *value,
             const wchar_t *tooltip, int col = 0, int width = 215) {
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
  const auto place = [&state](int group, int row) {
    if (!state.bindings.empty()) {
      state.bindings.back().group = group;
      state.bindings.back().row = row;
    }
  };

  // Shared profile selector stays visible on every tab.
  addText(state, -1, L"Config folder / Running instance", &s.targetExecutable,
          L"Target executable associated with this profile. The panel does not launch or inject it.",
          0, 300);

  // General: Rendering, Appearance, Color adjustments and Miscellaneous.
  addStatic(state, 0, L"Output API", L"Software renderer only", 0);
  place(0, 0);
  addStatic(state, 0, L"Adapter", L"No physical GPU selector", 0);
  place(0, 1);
  addStatic(state, 0, L"Vulkan", L"Device discovery only; no renderer or presentation", 0);
  place(0, 2);

  addChoice(state, 0, L"Theme", &s.theme, {L"Light", L"Dark", L"Follow OS"},
            L"Follow OS uses the Windows light/dark preference and high-contrast setting.", 1);
  place(1, 0);
  addStatic(state, 0, L"Color adjustments",
            L"Not exposed by the current profile schema", 1);
  place(2, 0);
  addChoice(state, 0, L"Logging level", &s.logLevel,
            {L"Off", L"Info", L"Warn", L"Verbose"}, L"Recorded logging preference.", 1);
  place(3, 0);
  addText(state, 0, L"Wrapper DLL path", &s.dllPath,
          L"Directory containing the wrapper DLLs. This panel does not inject them.", 1, 145);
  place(3, 1);
  addText(state, 0, L"Profile path", &s.profilePath,
          L"Per-game profile location. No files are created here unless you save.", 1, 145);
  place(3, 2);
  addText(state, 0, L"Config file", &s.configPath,
          L"INI file used by Apply and OK through the public C ABI.", 1, 145);
  place(3, 3);
  addText(state, 0, L"DXVK DLL directory", &s.dxvkDirectory,
          L"Your own prebuilt DXVK DLLs. The panel never loads, copies or launches them; "
          L"OV_DXVK_DIR overrides this value.", 1, 145);
  place(3, 4);

  // Glide: keep each field attached to the group that contains it.
  addStatic(state, 1, L"Glide ABI", L"2.x-shaped signatures", 0);
  place(0, 0);
  addStatic(state, 1, L"Onboard RAM",
            L"No hardware RAM; CPU-backed mirror only", 1);
  place(1, 0);
  addStatic(state, 1, L"Texture path",
            L"Software path; no physical TMU selection", 0);
  place(2, 0);
  for (const ov::panel::StatusCounts &row : ov::panel::statusMatrix()) {
    if (std::string(row.area) == "Glide") {
      addStatic(state, 1, L"Source status", statusLine(row), 0, statusMeaningTooltip());
      place(2, 1);
      break;
    }
  }
  addStatic(state, 1, L"Resolution",
            L"No Glide display-mode selector", 1);
  place(3, 0);
  addStatic(state, 1, L"Antialiasing",
            L"No hardware MSAA path", 1);
  place(3, 1);

  addBool(state, 1, L"LFB mirror", &s.glideLfbMirror,
          L"CPU mirror only; front/back reads alias the current target.", 0);
  place(4, 0);
  addStatic(state, 1, L"Readback",
            L"ARGB8888 rows from the CPU mirror only", 1);
  place(4, 0);
  addStatic(state, 1, L"Presentation",
            L"No WSI or retrace path", 1);
  place(4, 1);

  // DirectX: explicit group IDs keep fields aligned with the painted sections.
  addChoice(state, 2, L"Renderer", &s.renderer,
            {L"Software", L"Legacy (no runtime effect)"},
            L"Software is the only working renderer; there is no hardware card selector.", 0);
  place(0, 0);
  addStatic(state, 2, L"VRAM", L"CPU-backed only", 1,
            L"No physical VRAM selector; surfaces are backed by CPU memory.");
  place(0, 0);

  addChoice(state, 2, L"Texture filter", &s.textureFilter, {L"Nearest", L"Bilinear"},
            L"Software rasterizer filter recorded in the profile.", 0);
  place(1, 0);
  addNumber(state, 2, L"Anisotropy", &s.anisotropy, 1, 16,
            L"Recorded only; no hardware sampler validation.", 0);
  place(1, 1);

  addNumber(state, 2, L"Scaling (%)", &s.scaling, 50, 400,
            L"Allowed range: 50-400 percent.", 1);
  place(2, 0);
  addChoice(state, 2, L"Display mode", &s.fullscreen, {L"Windowed", L"Fullscreen"},
            L"Profile preference only; this UI does not change a display mode.", 1);
  place(2, 1);
  addChoice(state, 2, L"VSync behavior", &s.vsync, {L"Off", L"On", L"Adaptive"},
            L"Recorded preference; no scanout or present-timing validation is performed.", 1);
  place(2, 2);

  addChoice(state, 2, L"D3D9 back buffer", &s.d3d9BackBufferMirror,
            {L"Off", L"CPU snapshot"},
            L"CPU snapshot means GetBackBuffer returns a CPU-mirror snapshot; it is not WSI presentation.", 0);
  place(3, 0);
  addBool(state, 2, L"D3D12 CPU heaps", &s.d3d12CpuDescriptorHeaps,
          L"Descriptor heaps are CPU token heaps; no GPU-visible descriptors.", 0);
  place(3, 1);

  addNumber(state, 2, L"MSAA samples", &s.msaa, 0, 4,
            L"Recorded only; the shims do not perform hardware multisampling.", 1);
  place(4, 0);

  addStatic(state, 2, L"D3D11 exception", L"Zero-only", 0,
            L"Zero-only; no exception flags are accepted.");
  place(5, 0);
  addNumber(state, 2, L"D3D12 increment", &s.d3d12DescriptorIncrement, 1, 255,
            L"Shim token stride only, not a driver descriptor increment.", 1);
  place(5, 0);
}

void rebuildBrushes(AppState &state) {
  if (state.backgroundBrush != nullptr)
    DeleteObject(state.backgroundBrush);
  if (state.panelBrush != nullptr)
    DeleteObject(state.panelBrush);
  if (state.fieldBrush != nullptr)
    DeleteObject(state.fieldBrush);
  if (state.buttonBrush != nullptr)
    DeleteObject(state.buttonBrush);
  const Palette colors = palette(state.effectiveTheme == 1, state.highContrast);
  state.backgroundBrush = CreateSolidBrush(colors.background);
  state.panelBrush = CreateSolidBrush(colors.panel);
  state.fieldBrush = CreateSolidBrush(colors.field);
  state.buttonBrush = CreateSolidBrush(colors.button);
}

using SetWindowThemeFn = HRESULT(WINAPI *)(HWND, LPCWSTR, LPCWSTR);

void applyDarkComboTheme(HWND control, const AppState &state) {
  if (control == nullptr)
    return;
  HMODULE themeLibrary = LoadLibraryW(L"uxtheme.dll");
  if (themeLibrary == nullptr)
    return;
  const auto setWindowTheme =
      castProc<SetWindowThemeFn>(GetProcAddress(themeLibrary, "SetWindowTheme"));
  if (setWindowTheme != nullptr) {
    if (state.highContrast) {
      setWindowTheme(control, L"", nullptr);
    } else if (state.effectiveTheme == 1) {
      const HRESULT themed = setWindowTheme(control, L"DarkMode_CFD", nullptr);
      if (FAILED(themed))
        setWindowTheme(control, L"", nullptr);
    } else {
      setWindowTheme(control, nullptr, nullptr);
    }
  }
  FreeLibrary(themeLibrary);
}

void paintComboArrow(HWND control, const AppState &state) {
  RECT client{};
  GetClientRect(control, &client);
  if (client.right <= 0 || client.bottom <= 0)
    return;

  HDC hdc = GetDC(control);
  if (hdc == nullptr)
    return;

  const Palette colors = palette(state.effectiveTheme == 1, state.highContrast);
  const int arrowWidth = scale(18, state.dpi);
  RECT arrow{client.right - arrowWidth, 1, client.right - 1, client.bottom - 1};
  FillRect(hdc, &arrow, state.buttonBrush);

  HPEN border = CreatePen(PS_SOLID, 1, colors.border);
  const HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, border));
  MoveToEx(hdc, arrow.left, arrow.top + 1, nullptr);
  LineTo(hdc, arrow.left, arrow.bottom - 1);

  POINT triangle[3] = {
      {arrow.left + arrowWidth / 2 - scale(4, state.dpi), arrow.top + (arrow.bottom - arrow.top) / 2 - scale(2, state.dpi)},
      {arrow.left + arrowWidth / 2 + scale(4, state.dpi), arrow.top + (arrow.bottom - arrow.top) / 2 - scale(2, state.dpi)},
      {arrow.left + arrowWidth / 2, arrow.top + (arrow.bottom - arrow.top) / 2 + scale(3, state.dpi)},
  };
  HBRUSH glyph = CreateSolidBrush(colors.muted);
  const HBRUSH oldBrush = static_cast<HBRUSH>(SelectObject(hdc, glyph));
  Polygon(hdc, triangle, 3);
  SelectObject(hdc, oldBrush);
  SelectObject(hdc, oldPen);
  DeleteObject(glyph);
  DeleteObject(border);
  ReleaseDC(control, hdc);
}

LRESULT CALLBACK comboSubclassProc(HWND control, UINT message, WPARAM wParam, LPARAM lParam,
                                   UINT_PTR subclassId, DWORD_PTR referenceData) {
  auto *state = reinterpret_cast<AppState *>(referenceData);
  if (message == WM_NCDESTROY) {
    RemoveWindowSubclass(control, comboSubclassProc, subclassId);
    return DefSubclassProc(control, message, wParam, lParam);
  }
  const LRESULT result = DefSubclassProc(control, message, wParam, lParam);
  if (message == WM_PAINT && state != nullptr)
    paintComboArrow(control, *state);
  return result;
}

void refreshTheme(HWND window, AppState &state) {
  state.highContrast = osHighContrast();
  const bool dark = state.settings.theme == 1 ||
                    (state.settings.theme == 2 && osPrefersDark());
  state.effectiveTheme = dark ? 1 : 0;
  rebuildBrushes(state);
  for (const Binding &binding : state.bindings) {
    if (binding.kind == BindingKind::Choice || binding.kind == BindingKind::Bool ||
        (binding.tab == -1 && binding.kind == BindingKind::Text))
      applyDarkComboTheme(binding.control, state);
  }
  if (window != nullptr)
    RedrawWindow(window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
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

using GetOpenFileNameFn = BOOL(WINAPI *)(LPOPENFILENAMEW);

bool chooseFile(HWND owner, const wchar_t *filter, const wchar_t *title,
                std::wstring *selectedPath) {
  if (selectedPath == nullptr)
    return false;
  std::vector<wchar_t> path(32768, L'\0');
  OPENFILENAMEW dialog{};
  dialog.lStructSize = sizeof(dialog);
  dialog.hwndOwner = owner;
  dialog.lpstrFilter = filter;
  dialog.lpstrFile = path.data();
  dialog.nMaxFile = static_cast<DWORD>(path.size());
  dialog.lpstrTitle = title;
  dialog.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
  HMODULE commonDialogs = LoadLibraryW(L"comdlg32.dll");
  if (commonDialogs == nullptr)
    return false;
  const auto getOpenFileName =
      castProc<GetOpenFileNameFn>(GetProcAddress(commonDialogs, "GetOpenFileNameW"));
  const BOOL accepted = getOpenFileName != nullptr && getOpenFileName(&dialog);
  FreeLibrary(commonDialogs);
  if (!accepted)
    return false;
  *selectedPath = path.data();
  return true;
}

bool openInExplorer(const std::wstring &path, bool selectFile) {
  if (path.empty())
    return false;
  std::wstring command = L"explorer.exe ";
  if (selectFile)
    command += L"/select,";
  command += L"\"" + path + L"\"";
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process{};
  const BOOL started = CreateProcessW(nullptr, &command[0], nullptr, nullptr, FALSE,
                                      CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);
  if (!started)
    return false;
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return true;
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
    const DWORD labelStyle = WS_CHILD | WS_VISIBLE | SS_LEFT | SS_ENDELLIPSIS;
    binding.labelWindow = CreateWindowExW(0, L"STATIC", binding.label.c_str(), labelStyle,
                                          0, 0, 0, 0, window, nullptr, instance, nullptr);
    const DWORD commonStyle = WS_CHILD | WS_VISIBLE | WS_TABSTOP;
    if (binding.tab == -1 && binding.kind == BindingKind::Text) {
      binding.control = CreateWindowExW(WS_EX_CLIENTEDGE, L"COMBOBOX", nullptr,
                                        commonStyle | CBS_DROPDOWN | CBS_AUTOHSCROLL |
                                            CBS_HASSTRINGS | WS_VSCROLL,
                                        0, 0, 0, 0, window, nullptr, instance, nullptr);
      state.profileCombo = binding.control;
    } else {
      switch (binding.kind) {
      case BindingKind::Text:
        binding.control = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                          commonStyle | ES_AUTOHSCROLL, 0, 0, 0, 0,
                                          window, nullptr, instance, nullptr);
        break;
      case BindingKind::Number:
        binding.control = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                          commonStyle | ES_AUTOHSCROLL | ES_NUMBER, 0, 0, 0, 0,
                                          window, nullptr, instance, nullptr);
        break;
      case BindingKind::Choice:
      case BindingKind::Bool:
        binding.control = CreateWindowExW(0, L"COMBOBOX", nullptr,
                                          commonStyle | CBS_DROPDOWNLIST | CBS_HASSTRINGS,
                                          0, 0, 0, 0, window, nullptr, instance, nullptr);
        for (const std::wstring &choice : binding.choices)
          SendMessageW(binding.control, CB_ADDSTRING, 0,
                       reinterpret_cast<LPARAM>(choice.c_str()));
        break;
      case BindingKind::Static:
        binding.control = CreateWindowExW(0, L"STATIC", binding.staticValue.c_str(),
                                          WS_CHILD | WS_VISIBLE | SS_LEFT | SS_ENDELLIPSIS,
                                          0, 0, 0, 0, window, nullptr, instance, nullptr);
        break;
      }
    }
    if (binding.kind == BindingKind::Choice || binding.kind == BindingKind::Bool ||
        (binding.tab == -1 && binding.kind == BindingKind::Text)) {
      applyDarkComboTheme(binding.control, state);
      SetWindowSubclass(binding.control, comboSubclassProc, 1,
                        reinterpret_cast<DWORD_PTR>(&state));
    }
    addTooltip(window, state.tooltip, binding.control, binding.tooltip);
  }

  const struct { int id; const wchar_t *label; const wchar_t *tip; } profileButtons[] = {
      {kIdBrowseTarget, L">", L"Browse for a target executable."},
      {kIdClearTarget, L"X", L"Clear the selected target executable."},
      {kIdOpenTarget, L"O", L"Show the selected executable in File Explorer."},
      {kIdLoadConfig, L"\\", L"Load an INI configuration file."},
      {kIdAddTarget, L"Add", L"Add the current target to this session's profile list."},
  };
  for (const auto &spec : profileButtons) {
    HWND button = CreateWindowExW(0, L"BUTTON", spec.label,
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                  0, 0, 0, 0, window,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(spec.id)),
                                  instance, nullptr);
    state.profileButtons.push_back(button);
    addTooltip(window, state.tooltip, button, spec.tip);
  }

  const struct { int id; const wchar_t *label; const wchar_t *tip; } footerButtons[] = {
      {kIdOk, L"OK", L"Apply the current configuration and close the panel."},
      {kIdCancel, L"Cancel", L"Close without saving pending changes."},
      {kIdApply, L"Apply", L"Save the current configuration without closing."},
      {kIdAbout, L"About", L"Show project information and current limitations."},
  };
  for (const auto &spec : footerButtons) {
    HWND button = CreateWindowExW(0, L"BUTTON", spec.label,
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                  0, 0, 0, 0, window,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(spec.id)),
                                  instance, nullptr);
    state.footerButtons.push_back(button);
    addTooltip(window, state.tooltip, button, spec.tip);
  }
  for (HWND button : state.tabButtons) {
    const int index = static_cast<int>(GetDlgCtrlID(button)) - kIdTabBase;
    addTooltip(window, state.tooltip, button,
               index >= 0 && index < kTabCount ? std::wstring(kTabLabels[index]) + L" tab" : L"Tab");
  }
}

struct PanelGroup {
  RECT rect;
  const wchar_t *title;
};

std::vector<PanelGroup> panelGroups(HWND window, const AppState &state) {
  RECT client{};
  GetClientRect(window, &client);
  const int width = client.right;
  const int margin = scale(8, state.dpi);
  const int contentWidth = width - margin * 2;
  const int top = scale(166, state.dpi);
  const int bottom = client.bottom - scale(42, state.dpi);
  const int gap = scale(7, state.dpi);
  const int leftPercent = state.activeTab == 0 ? 60 : (state.activeTab == 1 ? 66 : 50);
  const int leftWidth = (contentWidth - gap) * leftPercent / 100;
  const int rightX = margin + leftWidth + gap;

  if (state.activeTab == 0) {
    return {
        {{margin, top, margin + leftWidth, bottom}, L"Rendering"},
        {{rightX, top, width - margin, top + scale(72, state.dpi)}, L"Appearance"},
        {{rightX, top + scale(79, state.dpi), width - margin,
          top + scale(151, state.dpi)}, L"Color adjustments"},
        {{rightX, top + scale(158, state.dpi), width - margin, bottom}, L"Miscellaneous"},
    };
  }
  if (state.activeTab == 1) {
    const int topCardBottom = top + scale(77, state.dpi);
    const int middleTop = top + scale(84, state.dpi);
    const int middleBottom = top + scale(183, state.dpi);
    const int miscTop = top + scale(190, state.dpi);
    return {
        {{margin, top, margin + leftWidth, topCardBottom}, L"3Dfx card"},
        {{rightX, top, width - margin, topCardBottom}, L"Onboard RAM"},
        {{margin, middleTop, margin + leftWidth, middleBottom}, L"Texturing"},
        {{rightX, middleTop, width - margin, middleBottom}, L"Resolution"},
        {{margin, miscTop, width - margin, bottom}, L"Miscellaneous"},
    };
  }

  const int videoBottom = top + scale(74, state.dpi);
  const int middleTop = top + scale(81, state.dpi);
  const int middleBottom = top + scale(181, state.dpi);
  const int lowerTop = top + scale(188, state.dpi);
  const int lowerBottom = top + scale(292, state.dpi);
  const int miscTop = top + scale(299, state.dpi);
  return {
      {{margin, top, width - margin, videoBottom}, L"Videocard"},
      {{margin, middleTop, margin + leftWidth, middleBottom}, L"Texturing"},
      {{rightX, middleTop, width - margin, middleBottom}, L"Resolution"},
      {{margin, lowerTop, margin + leftWidth, lowerBottom}, L"Behavior"},
      {{rightX, lowerTop, width - margin, lowerBottom}, L"Antialiasing (MSAA)"},
      {{margin, miscTop, width - margin, bottom}, L"Miscellaneous"},
  };
}

void layoutControls(HWND window, AppState &state) {
  RECT client{};
  GetClientRect(window, &client);
  const int clientWidth = client.right;
  const int clientHeight = client.bottom;
  const int margin = scale(8, state.dpi);
  const int contentWidth = clientWidth - margin * 2;

  // The banner space is intentionally empty; the selector adapts to available width.
  const int profileLabelY = scale(82, state.dpi);
  const int profileFieldY = scale(102, state.dpi);
  const int profileHeight = scale(23, state.dpi);
  const int smallButtonWidth = scale(22, state.dpi);
  const int addButtonWidth = scale(36, state.dpi);
  const int buttonGap = scale(2, state.dpi);
  const int buttonsWidth = smallButtonWidth * 4 + addButtonWidth + buttonGap * 4;
  const int profileFieldWidth = contentWidth - buttonsWidth - scale(4, state.dpi);

  for (const Binding &binding : state.bindings) {
    if (binding.tab != -1)
      continue;
    SetWindowPos(binding.labelWindow, nullptr, margin, profileLabelY,
                 contentWidth, scale(16, state.dpi), SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(binding.control, nullptr, margin, profileFieldY,
                 profileFieldWidth, scale(145, state.dpi), SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(binding.labelWindow, SW_SHOW);
    ShowWindow(binding.control, SW_SHOW);
  }

  int buttonX = margin + profileFieldWidth + scale(4, state.dpi);
  for (size_t i = 0; i < state.profileButtons.size(); ++i) {
    const int buttonWidth = i == 4 ? addButtonWidth : smallButtonWidth;
    SetWindowPos(state.profileButtons[i], nullptr, buttonX, profileFieldY,
                 buttonWidth, profileHeight, SWP_NOZORDER | SWP_NOACTIVATE);
    buttonX += buttonWidth + buttonGap;
  }

  const int tabY = scale(140, state.dpi);
  const int tabHeight = scale(25, state.dpi);
  for (int i = 0; i < kTabCount; ++i) {
    const int left = margin + (contentWidth * i) / kTabCount;
    const int right = margin + (contentWidth * (i + 1)) / kTabCount;
    SetWindowPos(state.tabButtons[static_cast<size_t>(i)], nullptr, left, tabY,
                 right - left, tabHeight, SWP_NOZORDER | SWP_NOACTIVATE);
  }

  const std::vector<PanelGroup> groups = panelGroups(window, state);
  for (const Binding &binding : state.bindings) {
    if (binding.tab < 0)
      continue;
    const BOOL visible = binding.tab == state.activeTab ? TRUE : FALSE;
    if (binding.group < 0 || binding.group >= static_cast<int>(groups.size())) {
      ShowWindow(binding.labelWindow, SW_HIDE);
      ShowWindow(binding.control, SW_HIDE);
      continue;
    }

    const RECT &group = groups[static_cast<size_t>(binding.group)].rect;
    int x = group.left + scale(8, state.dpi);
    int fieldWidth = group.right - group.left - scale(16, state.dpi);
    const bool splitGroup =
        (state.activeTab == 1 && binding.group == 4) ||
        (state.activeTab == 2 && (binding.group == 0 || binding.group == 5));
    if (splitGroup) {
      const int columnGap = scale(8, state.dpi);
      const int innerWidth = group.right - group.left - scale(16, state.dpi) - columnGap;
      const int columnWidth = innerWidth / 2;
      x += binding.col * (columnWidth + columnGap);
      fieldWidth = columnWidth;
    }

    if (state.activeTab == 2) {
      // DirectX groups use compact, aligned label/value rows; the row spacing
      // is computed within each group so controls never collide with headings.
      const int y = group.top + scale(27, state.dpi) + binding.row * scale(25, state.dpi);
      const int labelWidth = scale(104, state.dpi);
      const int controlX = x + labelWidth + scale(4, state.dpi);
      const int controlWidth = fieldWidth - labelWidth - scale(4, state.dpi);
      SetWindowPos(binding.labelWindow, nullptr, x, y + scale(2, state.dpi),
                   labelWidth, scale(20, state.dpi), SWP_NOZORDER | SWP_NOACTIVATE);
      const int controlHeight =
          binding.kind == BindingKind::Choice || binding.kind == BindingKind::Bool
              ? scale(126, state.dpi)
              : scale(22, state.dpi);
      SetWindowPos(binding.control, nullptr, controlX, y,
                   controlWidth, controlHeight, SWP_NOZORDER | SWP_NOACTIVATE);
    } else {
      const bool generalMisc = state.activeTab == 0 && binding.group == 3;
      const int rowStep = state.activeTab == 0 && binding.group == 0
                              ? scale(48, state.dpi)
                              : scale(generalMisc ? 35 : 36, state.dpi);
      const int topPadding = generalMisc ? scale(24, state.dpi) : scale(26, state.dpi);
      const int labelHeight = generalMisc ? scale(13, state.dpi) : scale(14, state.dpi);
      const int controlOffset = generalMisc ? scale(13, state.dpi) : scale(14, state.dpi);
      const int y = group.top + topPadding + binding.row * rowStep;
      SetWindowPos(binding.labelWindow, nullptr, x, y,
                   fieldWidth, labelHeight, SWP_NOZORDER | SWP_NOACTIVATE);
      const int controlHeight =
          binding.kind == BindingKind::Choice || binding.kind == BindingKind::Bool
              ? scale(126, state.dpi)
              : scale(20, state.dpi);
      SetWindowPos(binding.control, nullptr, x, y + controlOffset,
                   fieldWidth, controlHeight, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    ShowWindow(binding.labelWindow, visible);
    ShowWindow(binding.control, visible);
  }

  // Footer buttons remain within the minimum client width.
  const int footerY = clientHeight - scale(31, state.dpi);
  const int footerHeight = scale(25, state.dpi);
  const int footerWidth = scale(86, state.dpi);
  const int footerPositions[4] = {
      scale(18, state.dpi), scale(116, state.dpi),
      scale(233, state.dpi), clientWidth - scale(107, state.dpi)};
  for (size_t i = 0; i < state.footerButtons.size(); ++i) {
    SetWindowPos(state.footerButtons[i], nullptr, footerPositions[i], footerY,
                 footerWidth, footerHeight, SWP_NOZORDER | SWP_NOACTIVATE);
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
      if (binding.text != nullptr) {
        SetWindowTextW(binding.control, widen(*binding.text).c_str());
        if (binding.tab == -1 && !binding.text->empty()) {
          const std::wstring current = widen(*binding.text);
          const LRESULT found = SendMessageW(binding.control, CB_FINDSTRINGEXACT,
                                             static_cast<WPARAM>(-1),
                                             reinterpret_cast<LPARAM>(current.c_str()));
          if (found == CB_ERR) {
            SendMessageW(binding.control, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(current.c_str()));
            SendMessageW(binding.control, CB_SETCURSEL,
                         SendMessageW(binding.control, CB_GETCOUNT, 0, 0) - 1, 0);
          } else {
            SendMessageW(binding.control, CB_SETCURSEL, found, 0);
          }
        }
      }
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

void drawGroups(HWND window, HDC hdc, const AppState &state) {
  const std::vector<PanelGroup> groups = panelGroups(window, state);
  const Palette colors = palette(state.effectiveTheme == 1, state.highContrast);
  HPEN pen = CreatePen(PS_SOLID, 1, colors.border);
  const HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, pen));
  for (const PanelGroup &group : groups) {
    RECT rect = group.rect;
    FillRect(hdc, &rect, state.panelBrush);
    Rectangle(hdc, rect.left, rect.top, rect.right, rect.bottom);
    RECT title{rect.left + scale(7, state.dpi), rect.top + scale(4, state.dpi),
               rect.right - scale(7, state.dpi), rect.top + scale(20, state.dpi)};
    SIZE captionSize{};
    GetTextExtentPoint32W(hdc, group.title,
                          static_cast<int>(std::wcslen(group.title)), &captionSize);
    RECT captionMask{title.left - scale(2, state.dpi), rect.top,
                     title.left + captionSize.cx + scale(7, state.dpi), title.bottom};
    if (captionMask.right > title.right)
      captionMask.right = title.right;
    FillRect(hdc, &captionMask, state.panelBrush);
    drawText(hdc, group.title, title, colors.muted, DT_LEFT | DT_SINGLELINE);
  }
  SelectObject(hdc, oldPen);
  DeleteObject(pen);
}

void paint(HWND window, AppState &state) {
  PAINTSTRUCT paintInfo{};
  const HDC hdc = BeginPaint(window, &paintInfo);
  FillRect(hdc, &paintInfo.rcPaint, state.backgroundBrush);
  drawGroups(window, hdc, state);

  // TODO(branding): Keep the banner slot above the profile selector intentionally empty.
  // We will design that banner collaboratively later; do not add placeholder artwork or text.
  HPEN divider = CreatePen(PS_SOLID, 1, palette(state.effectiveTheme == 1, state.highContrast).border);
  HPEN oldDivider = static_cast<HPEN>(SelectObject(hdc, divider));
  MoveToEx(hdc, scale(8, state.dpi), scale(75, state.dpi), nullptr);
  LineTo(hdc, scale(438, state.dpi), scale(75, state.dpi));
  SelectObject(hdc, oldDivider);
  DeleteObject(divider);

  EndPaint(window, &paintInfo);
}

void drawButton(const DRAWITEMSTRUCT &item, const AppState &state) {
  const Palette colors = palette(state.effectiveTheme == 1, state.highContrast);
  const bool pressed = (item.itemState & ODS_SELECTED) != 0;
  const bool disabled = (item.itemState & ODS_DISABLED) != 0;
  const COLORREF fillColor = pressed ? colors.accent
                                     : (disabled ? colors.panel : colors.button);
  const COLORREF textColor = pressed ? colors.accentText
                                     : (disabled ? colors.muted : colors.text);

  RECT rect = item.rcItem;
  HBRUSH fill = CreateSolidBrush(fillColor);
  FillRect(item.hDC, &rect, fill);
  DeleteObject(fill);

  HPEN border = CreatePen(PS_SOLID, 1, colors.border);
  const HPEN oldPen = static_cast<HPEN>(SelectObject(item.hDC, border));
  const HGDIOBJ oldBrush = SelectObject(item.hDC, GetStockObject(NULL_BRUSH));
  Rectangle(item.hDC, rect.left, rect.top, rect.right, rect.bottom);
  SelectObject(item.hDC, oldBrush);
  SelectObject(item.hDC, oldPen);
  DeleteObject(border);

  const int length = GetWindowTextLengthW(item.hwndItem);
  std::wstring caption(static_cast<size_t>(length > 0 ? length : 0) + 1, L'\0');
  const int copied = GetWindowTextW(item.hwndItem, &caption[0],
                                    static_cast<int>(caption.size()));
  caption.resize(static_cast<size_t>(copied > 0 ? copied : 0));

  RECT textRect = rect;
  InflateRect(&textRect, -scale(4, state.dpi), -scale(2, state.dpi));
  SetTextColor(item.hDC, textColor);
  SetBkMode(item.hDC, TRANSPARENT);
  DrawTextW(item.hDC, caption.c_str(), static_cast<int>(caption.size()), &textRect,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

  if ((item.itemState & ODS_FOCUS) != 0) {
    RECT focus = rect;
    InflateRect(&focus, -scale(4, state.dpi), -scale(4, state.dpi));
    DrawFocusRect(item.hDC, &focus);
  }
}

void drawTab(const DRAWITEMSTRUCT &item, const AppState &state) {
  const int index = static_cast<int>(item.CtlID) - kIdTabBase;
  if (index < 0 || index >= kTabCount)
    return;
  const Palette colors = palette(state.effectiveTheme == 1, state.highContrast);
  const bool active = index == state.activeTab;
  const HBRUSH brush = active ? state.panelBrush : state.backgroundBrush;
  FillRect(item.hDC, &item.rcItem, brush);
  HPEN pen = CreatePen(PS_SOLID, 1, active ? colors.accent : colors.border);
  const HPEN oldPen = static_cast<HPEN>(SelectObject(item.hDC, pen));
  Rectangle(item.hDC, item.rcItem.left, item.rcItem.top, item.rcItem.right, item.rcItem.bottom);
  SelectObject(item.hDC, oldPen);
  DeleteObject(pen);
  RECT text = item.rcItem;
  drawText(item.hDC, kTabLabels[index], text, active ? colors.accent : colors.text,
           DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  if ((item.itemState & ODS_FOCUS) != 0)
    DrawFocusRect(item.hDC, &item.rcItem);
}

bool saveCurrentSettings(HWND window, AppState &state) {
  state.notices = readControls(state);
  if (!state.notices.empty()) {
    state.status = L"Correct the highlighted values before saving.";
    InvalidateRect(window, nullptr, TRUE);
    return false;
  }
  std::vector<std::string> errors;
  const std::string path = state.settings.configPath;
  if (ov::panel::saveSettings(path, state.settings, &errors)) {
    state.status = L"Saved: " + widen(path);
    state.notices.clear();
    InvalidateRect(window, nullptr, TRUE);
    return true;
  }
  state.status = L"Configuration was not saved.";
  state.notices = convertMessages(errors);
  std::wstring details = state.status + L"\n";
  for (const std::wstring &notice : state.notices)
    details += L"\n" + notice;
  MessageBoxW(window, details.c_str(), L"OpenVoodoo configuration", MB_OK | MB_ICONWARNING);
  InvalidateRect(window, nullptr, TRUE);
  return false;
}

void loadConfigFile(HWND window, AppState &state) {
  static const wchar_t filter[] =
      L"OpenVoodoo configuration (*.ini)\0*.ini\0All files (*.*)\0*.*\0\0";
  std::wstring selected;
  if (!chooseFile(window, filter, L"Load OpenVoodoo configuration", &selected))
    return;
  ov::panel::Settings loaded;
  std::vector<std::string> warnings;
  if (!ov::panel::loadSettings(narrow(selected), &loaded, &warnings)) {
    state.status = L"Could not load: " + selected;
    state.notices = convertMessages(warnings);
    InvalidateRect(window, nullptr, TRUE);
    return;
  }
  state.settings = loaded;
  state.notices = convertMessages(warnings);
  state.status = L"Loaded: " + selected;
  writeControls(state);
  refreshTheme(window, state);
  layoutControls(window, state);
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
    state->status = L"Ready";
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
    if (command == kIdBrowseTarget) {
      static const wchar_t filter[] = L"Applications (*.exe)\0*.exe\0All files (*.*)\0*.*\0\0";
      std::wstring selected;
      if (chooseFile(window, filter, L"Select target executable", &selected)) {
        SetWindowTextW(state->profileCombo, selected.c_str());
        state->settings.targetExecutable = narrow(selected);
        state->status = L"Target selected";
        state->notices.clear();
      }
      InvalidateRect(window, nullptr, TRUE);
      return 0;
    }
    if (command == kIdClearTarget) {
      SetWindowTextW(state->profileCombo, L"");
      state->settings.targetExecutable.clear();
      state->status = L"Target cleared";
      state->notices.clear();
      InvalidateRect(window, nullptr, TRUE);
      return 0;
    }
    if (command == kIdOpenTarget) {
      const std::wstring selected = windowText(state->profileCombo);
      state->status = openInExplorer(selected, true)
                          ? L"Opened target location"
                          : L"Select an existing target executable first";
      InvalidateRect(window, nullptr, TRUE);
      return 0;
    }
    if (command == kIdLoadConfig) {
      loadConfigFile(window, *state);
      return 0;
    }
    if (command == kIdAddTarget) {
      const std::wstring selected = windowText(state->profileCombo);
      if (selected.empty()) {
        state->status = L"Enter or browse to a target before adding it";
      } else {
        const LRESULT found = SendMessageW(state->profileCombo, CB_FINDSTRINGEXACT,
                                           static_cast<WPARAM>(-1),
                                           reinterpret_cast<LPARAM>(selected.c_str()));
        if (found == CB_ERR) {
          SendMessageW(state->profileCombo, CB_ADDSTRING, 0,
                       reinterpret_cast<LPARAM>(selected.c_str()));
          SendMessageW(state->profileCombo, CB_SETCURSEL,
                       SendMessageW(state->profileCombo, CB_GETCOUNT, 0, 0) - 1, 0);
        } else {
          SendMessageW(state->profileCombo, CB_SETCURSEL, found, 0);
        }
        state->settings.targetExecutable = narrow(selected);
        state->status = L"Target added to this session's profile list";
      }
      InvalidateRect(window, nullptr, TRUE);
      return 0;
    }
    if (command == kIdApply) {
      saveCurrentSettings(window, *state);
      return 0;
    }
    if (command == kIdOk) {
      if (saveCurrentSettings(window, *state))
        DestroyWindow(window);
      return 0;
    }
    if (command == kIdCancel) {
      DestroyWindow(window);
      return 0;
    }
    if (command == kIdAbout) {
      const std::wstring about = L"OpenVoodoo " + widen(ov_version()) +
          L"\nAn open compatibility layer for legacy graphics APIs.\n\n" + limitationTooltip();
      MessageBoxW(window, about.c_str(), L"About OpenVoodoo", MB_OK | MB_ICONINFORMATION);
      return 0;
    }
    break;
  }
  case WM_DRAWITEM:
    if (state != nullptr && lParam != 0) {
      const auto &item = *reinterpret_cast<const DRAWITEMSTRUCT *>(lParam);
      const int controlId = static_cast<int>(item.CtlID);
      if (controlId >= kIdTabBase && controlId < kIdTabBase + kTabCount)
        drawTab(item, *state);
      else
        drawButton(item, *state);
    }
    return TRUE;
  case WM_CTLCOLORLISTBOX:
    if (state == nullptr)
      break;
    SetTextColor(reinterpret_cast<HDC>(wParam),
                 palette(state->effectiveTheme == 1, state->highContrast).text);
    SetBkMode(reinterpret_cast<HDC>(wParam), OPAQUE);
    SetBkColor(reinterpret_cast<HDC>(wParam),
               palette(state->effectiveTheme == 1, state->highContrast).field);
    return reinterpret_cast<LRESULT>(state->fieldBrush);
  case WM_CTLCOLORSTATIC: {
    if (state == nullptr)
      break;
    const HWND control = reinterpret_cast<HWND>(lParam);
    wchar_t className[32]{};
    GetClassNameW(control, className, static_cast<int>(sizeof(className) / sizeof(className[0])));
    const Palette colors = palette(state->effectiveTheme == 1, state->highContrast);
    HDC hdc = reinterpret_cast<HDC>(wParam);
    if (lstrcmpiW(className, L"ComboBox") == 0) {
      SetTextColor(hdc, colors.text);
      SetBkMode(hdc, OPAQUE);
      SetBkColor(hdc, colors.field);
      return reinterpret_cast<LRESULT>(state->fieldBrush);
    }

    // Static children are opaque and use the surface their group is painted with.
    HBRUSH brush = state->backgroundBrush;
    COLORREF background = colors.background;
    COLORREF foreground = colors.text;
    for (const Binding &binding : state->bindings) {
      if (control != binding.labelWindow && control != binding.control)
        continue;
      if (binding.tab >= 0) {
        brush = state->panelBrush;
        background = colors.panel;
      }
      if (control == binding.control && binding.kind == BindingKind::Static)
        foreground = colors.muted;
      break;
    }
    SetTextColor(hdc, foreground);
    SetBkMode(hdc, OPAQUE);
    SetBkColor(hdc, background);
    return reinterpret_cast<LRESULT>(brush);
  }
  case WM_CTLCOLORBTN:
    if (state == nullptr)
      break;
    SetTextColor(reinterpret_cast<HDC>(wParam),
                 palette(state->effectiveTheme == 1, state->highContrast).text);
    SetBkMode(reinterpret_cast<HDC>(wParam), OPAQUE);
    SetBkColor(reinterpret_cast<HDC>(wParam),
               palette(state->effectiveTheme == 1, state->highContrast).button);
    return reinterpret_cast<LRESULT>(state->buttonBrush);
  case WM_CTLCOLOREDIT:
    if (state == nullptr)
      break;
    SetTextColor(reinterpret_cast<HDC>(wParam),
                 palette(state->effectiveTheme == 1, state->highContrast).text);
    SetBkMode(reinterpret_cast<HDC>(wParam), OPAQUE);
    SetBkColor(reinterpret_cast<HDC>(wParam),
               palette(state->effectiveTheme == 1, state->highContrast).field);
    return reinterpret_cast<LRESULT>(state->fieldBrush);
  case WM_SETTINGCHANGE:
  case kWmThemeChanged:
    if (state != nullptr)
      refreshTheme(window, *state);
    return 0;
  case WM_GETMINMAXINFO:
    if (state != nullptr) {
      auto *limits = reinterpret_cast<MINMAXINFO *>(lParam);
      RECT minimumClient{0, 0, scale(446, state->dpi), scale(565, state->dpi)};
      const DWORD windowStyle = static_cast<DWORD>(GetWindowLongPtrW(window, GWL_STYLE));
      const DWORD extendedStyle = static_cast<DWORD>(GetWindowLongPtrW(window, GWL_EXSTYLE));
      AdjustWindowRectEx(&minimumClient, windowStyle, FALSE, extendedStyle);
      limits->ptMinTrackSize.x = minimumClient.right - minimumClient.left;
      limits->ptMinTrackSize.y = minimumClient.bottom - minimumClient.top;
    }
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
  case WM_SIZE:
    if (state != nullptr && wParam != SIZE_MINIMIZED) {
      RECT client{};
      GetClientRect(window, &client);
      if (client.right > scale(200, state->dpi) && client.bottom > scale(200, state->dpi))
        layoutControls(window, *state);
    }
    return 0;
  case WM_ERASEBKGND:
    if (state != nullptr) {
      RECT client{};
      GetClientRect(window, &client);
      FillRect(reinterpret_cast<HDC>(wParam), &client, state->backgroundBrush);
      return 1;
    }
    break;
  case WM_PAINT:
    if (state != nullptr)
      paint(window, *state);
    return 0;
  case WM_DESTROY:
    PostQuitMessage(0);
    return 0;
  case WM_NCDESTROY:
    if (state != nullptr) {
      if (state->backgroundBrush != nullptr)
        DeleteObject(state->backgroundBrush);
      if (state->panelBrush != nullptr)
        DeleteObject(state->panelBrush);
      if (state->fieldBrush != nullptr)
        DeleteObject(state->fieldBrush);
      if (state->buttonBrush != nullptr)
        DeleteObject(state->buttonBrush);
      SetWindowLongPtrW(window, GWLP_USERDATA, 0);
    }
    return 0;
  default:
    break;
  }
  return DefWindowProcW(window, message, wParam, lParam);
}

} // namespace

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int showCommand) {
  enableDpiAwareness();
  INITCOMMONCONTROLSEX controls{};
  controls.dwSize = sizeof(controls);
  controls.dwICC = ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES;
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
  const DWORD style = WS_OVERLAPPEDWINDOW;
  const DWORD extendedStyle = WS_EX_CONTROLPARENT | WS_EX_CLIENTEDGE;
  RECT desiredClient{0, 0, 446, 565};
  AdjustWindowRectEx(&desiredClient, style, FALSE, extendedStyle);
  const std::wstring title =
      std::wstring(L"OpenVoodoo ") + widen(ov_version()) + L" - Control Panel";
  HWND window = CreateWindowExW(extendedStyle, windowClass.lpszClassName, title.c_str(),
                                style, CW_USEDEFAULT, CW_USEDEFAULT,
                                desiredClient.right - desiredClient.left,
                                desiredClient.bottom - desiredClient.top,
                                nullptr, nullptr, instance, state.get());
  if (window == nullptr)
    return 1;

  state->dpi = static_cast<int>(queryDpi(window));
  RECT scaledClient{0, 0, scale(446, state->dpi), scale(565, state->dpi)};
  AdjustWindowRectEx(&scaledClient, style, FALSE, extendedStyle);
  SetWindowPos(window, nullptr, 80, 80,
               scaledClient.right - scaledClient.left,
               scaledClient.bottom - scaledClient.top,
               SWP_NOZORDER | SWP_NOACTIVATE);

  ACCEL accelerators[] = {
      {FCONTROL | FVIRTKEY, VK_TAB, static_cast<WORD>(kIdNextTab)},
      {FCONTROL | FSHIFT | FVIRTKEY, VK_TAB, static_cast<WORD>(kIdPrevTab)}};
  HACCEL acceleratorTable = CreateAcceleratorTableW(accelerators, 2);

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
