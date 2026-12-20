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
constexpr UINT kWmThemeChanged = 0x031a;

const wchar_t *const kTabLabels[kTabCount] = {L"General", L"Glide", L"DirectX"};

enum class BindingKind { Text, Number, Choice, Check, Radio, Static };

struct Binding {
  int tab = 0;
  BindingKind kind = BindingKind::Static;
  int row = 0;
  int col = 0;
  int group = 0;
  std::wstring label;
  std::wstring tooltip;
  std::string *text = nullptr;
  int *number = nullptr;
  int minValue = 0;
  int maxValue = 0;
  std::vector<std::wstring> choices;
  std::wstring staticValue;
  HWND labelWindow = nullptr;
  HWND control = nullptr;
  std::vector<HWND> extraControls;
  bool reverseRadioValues = false;
};

struct AppState {
  ov::panel::Settings settings;
  std::vector<Binding> bindings;
  HWND tabControl = nullptr;
  std::vector<HWND> profileButtons;
  std::vector<int> profileButtonWidths;
  std::vector<HWND> footerButtons;
  HWND profileCombo = nullptr;
  HWND statusLabel = nullptr;
  HWND tooltip = nullptr;
  int activeTab = 0;
  int dpi = 96;
  int nextRow[kTabCount][3] = {};
  std::wstring status;
  std::vector<std::wstring> notices;
  bool statusIsError = false;
  bool statusTooltipRegistered = false;
  bool dirty = false;
  bool updatingControls = false;
  HBRUSH backgroundBrush = nullptr;
  HBRUSH fieldBrush = nullptr;
  bool highContrast = false;
};

struct Palette {
  COLORREF background;
  COLORREF field;
  COLORREF border;
  COLORREF text;
  COLORREF errorText;
};

Palette palette(bool highContrast) {
  if (highContrast) {
    const COLORREF windowText = GetSysColor(COLOR_WINDOWTEXT);
    return {GetSysColor(COLOR_3DFACE), GetSysColor(COLOR_WINDOW),
            GetSysColor(COLOR_3DSHADOW), windowText, windowText};
  }
  return {RGB(240, 240, 240), RGB(255, 255, 255), RGB(128, 128, 128),
          RGB(0, 0, 0), RGB(156, 0, 0)};
}



using SetDpiAwarenessFn = BOOL(WINAPI *)(void *);
using GetDpiForWindowFn = UINT(WINAPI *)(HWND);

template <typename Fn> Fn castProc(FARPROC proc) {
  Fn result = nullptr;
  std::memcpy(&result, &proc, sizeof(result));
  return result;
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

bool osHighContrast() {
  HIGHCONTRASTW contrast{};
  contrast.cbSize = sizeof(contrast);
  return SystemParametersInfoW(SPI_GETHIGHCONTRAST, 0, &contrast, 0) != 0 &&
         (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

int scale(int value, int dpi) { return MulDiv(value, dpi, 96); }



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
             const wchar_t *tooltip, int col = 0) {
  Binding &binding = addBinding(state, tab, col, BindingKind::Text, label, tooltip);
  binding.text = value;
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



void addCheck(AppState &state, int tab, const wchar_t *label, int *value,
              const wchar_t *tooltip, int col = 0) {
  Binding &binding = addBinding(state, tab, col, BindingKind::Check, label, tooltip);
  binding.number = value;
}

void addRadio(AppState &state, int tab, int *value,
              std::vector<std::wstring> choices, const wchar_t *tooltip, int col = 0,
              bool reverseValues = false) {
  Binding &binding = addBinding(state, tab, col, BindingKind::Radio, L"", tooltip);
  binding.number = value;
  binding.choices = std::move(choices);
  binding.reverseRadioValues = reverseValues;
}

void addStatic(AppState &state, int tab, const std::wstring &label, const std::wstring &value,
               int col = 0, const std::wstring &tooltip = L"") {
  Binding &binding = addBinding(state, tab, col, BindingKind::Static, label.c_str(), nullptr);
  binding.staticValue = value;
  binding.tooltip = tooltip;
}

void populateBindings(AppState &state) {
  ov::panel::Settings &settings = state.settings;
  const auto place = [&state](int group, int row) {
    if (!state.bindings.empty()) {
      state.bindings.back().group = group;
      state.bindings.back().row = row;
    }
  };

  addText(state, -1, L"Config folder / Running instance", &settings.targetExecutable,
          L"Target executable associated with this profile. The panel does not launch or inject it.",
          0);

  // General tab: full-width Rendering and Appearance; paired lower groups.
  addChoice(state, 0, L"Output API", &settings.renderer,
            {L"Software", L"Legacy (no runtime effect)"},
            L"Software is the only active renderer. Legacy is retained for old profiles.", 0);
  place(0, 0);
  addStatic(state, 0, L"Adapter(s) to use / enable",
            L"No physical GPU selector is implemented", 1);
  place(0, 0);
  addStatic(state, 0, L"Vulkan device discovery",
            L"Discovery only; no renderer or presentation path", 0);
  place(0, 1);
  addStatic(state, 0, L"Full Screen Output",
            L"Uses the host application's window", 1);
  place(0, 1);

  addRadio(state, 0, &settings.fullscreen,
           {L"Full Screen", L"Windowed"},
           L"Profile preference only; the panel does not change the display mode.", 0, true);
  place(1, 0);
  addNumber(state, 0, L"Scaling (%)", &settings.scaling, 50, 400,
            L"Allowed profile range: 50-400 percent.", 1);
  place(1, 0);
  addChoice(state, 0, L"VSync behavior", &settings.vsync,
            {L"Off", L"On", L"Adaptive"},
            L"Recorded preference; no scanout or present-timing validation.", 1);
  place(1, 1);

  addStatic(state, 0, L"Color adjustments",
            L"Brightness, color and contrast controls are not in the profile schema", 0);
  place(2, 0);

  addChoice(state, 0, L"Logging level", &settings.logLevel,
            {L"Off", L"Info", L"Warn", L"Verbose"}, L"Recorded logging preference.", 0);
  place(3, 0);
  addText(state, 0, L"DLL path", &settings.dllPath,
          L"Directory containing the wrapper DLLs. This panel does not inject them.", 0);
  place(3, 1);
  addText(state, 0, L"Profile", &settings.profilePath,
          L"Per-game profile location. No files are created here unless you save.", 0);
  place(3, 2);
  addText(state, 0, L"Config file", &settings.configPath,
          L"INI file used by Apply and OK through the public C ABI.", 0);
  place(3, 3);
  addText(state, 0, L"DXVK path", &settings.dxvkDirectory,
          L"User-supplied prebuilt DXVK DLLs. They are never loaded or launched by this panel.", 0);
  place(3, 4);

  // Glide tab: two top information fields, side-by-side middle groups and
  // a two-column Miscellaneous group, mirroring the reference composition.
  addStatic(state, 1, L"Glide ABI",
            L"2.x-shaped signatures", 0);
  place(0, 0);
  addStatic(state, 1, L"Onboard RAM",
            L"CPU-backed mirror only; no physical TMU/RAM", 1);
  place(0, 0);

  addStatic(state, 1, L"Texture path",
            L"Software path; no physical TMU selection", 0);
  place(1, 0);
  addStatic(state, 1, L"Readback",
            L"ARGB8888 rows from the CPU mirror", 0);
  place(1, 1);
  addStatic(state, 1, L"Resolution",
            L"No Glide display-mode selector", 0);
  place(2, 0);
  addStatic(state, 1, L"Antialiasing (MSAA)",
            L"No hardware multisampling path", 0);
  place(3, 0);

  addCheck(state, 1, L"Enable CPU LFB mirror", &settings.glideLfbMirror,
           L"Front/back reads alias the current CPU mirror.", 0);
  place(4, 0);
  addStatic(state, 1, L"Presentation",
            L"No WSI or retrace path", 1);
  place(4, 0);
  addStatic(state, 1, L"ABI scope",
            L"Glide 2.x-shaped; not exact Glide 3.x ABI", 1);
  place(4, 1);

  // DirectX tab: videocard, texturing/resolution, behavior/MSAA, miscellaneous.
  addStatic(state, 2, L"Renderer",
            L"Software rasterizer", 0);
  place(0, 0);
  addStatic(state, 2, L"VRAM",
            L"CPU-backed software surfaces; no hardware VRAM", 1);
  place(0, 0);

  addChoice(state, 2, L"Texture filter", &settings.textureFilter,
            {L"Nearest", L"Bilinear"},
            L"Software rasterizer filter recorded in the profile.", 0);
  place(1, 0);
  addNumber(state, 2, L"Anisotropy", &settings.anisotropy, 1, 16,
            L"Recorded only; no hardware sampler validation.", 0);
  place(1, 1);

  addStatic(state, 2, L"Display mode",
            L"No DirectX display-mode selector", 0);
  place(2, 0);
  addStatic(state, 2, L"Scaling",
            L"Set on the General tab", 0);
  place(2, 1);

  addCheck(state, 2, L"Return CPU-mirror back buffer",
           &settings.d3d9BackBufferMirror,
           L"GetBackBuffer returns a CPU-mirror snapshot; it is not WSI presentation.", 0);
  place(3, 0);
  addCheck(state, 2, L"Use CPU descriptor heaps",
           &settings.d3d12CpuDescriptorHeaps,
           L"Descriptor heaps are CPU token heaps; no GPU-visible descriptors.", 0);
  place(3, 1);

  addChoice(state, 2, L"MSAA samples", &settings.msaa,
            {L"0", L"1", L"2", L"3", L"4"},
            L"Recorded only; the shims do not perform hardware multisampling.", 0);
  place(4, 0);

  addStatic(state, 2, L"D3D11 exception mode",
            L"Zero-only; no exception flags accepted", 0);
  place(5, 0);
  addNumber(state, 2, L"D3D12 descriptor increment",
            &settings.d3d12DescriptorIncrement, 1, 255,
            L"Shim token stride only, not a driver descriptor increment.", 1);
  place(5, 0);
}



void rebuildBrushes(AppState &state) {
  if (state.backgroundBrush != nullptr)
    DeleteObject(state.backgroundBrush);
  if (state.fieldBrush != nullptr)
    DeleteObject(state.fieldBrush);

  const Palette colors = palette(state.highContrast);
  state.backgroundBrush = CreateSolidBrush(colors.background);
  state.fieldBrush = CreateSolidBrush(colors.field);
}

void refreshSystemColors(HWND window, AppState &state) {
  state.highContrast = osHighContrast();
  rebuildBrushes(state);
  if (window != nullptr)
    RedrawWindow(window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}



void addTooltip(HWND owner, HWND tooltip, HWND control, const std::wstring &text) {
  if (tooltip == nullptr || control == nullptr || text.empty())
    return;
  TOOLINFOW tool{};
  tool.cbSize = sizeof(tool);
  tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
  tool.hwnd = owner;
  tool.uId = reinterpret_cast<UINT_PTR>(control);
  tool.lpszText = const_cast<wchar_t *>(text.c_str());
  SendMessageW(tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
}

void updateStatusTooltip(HWND owner, AppState &state) {
  if (state.tooltip == nullptr || state.statusLabel == nullptr)
    return;
  TOOLINFOW tool{};
  tool.cbSize = sizeof(tool);
  tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
  tool.hwnd = owner;
  tool.uId = reinterpret_cast<UINT_PTR>(state.statusLabel);
  tool.lpszText = const_cast<wchar_t *>(state.status.c_str());
  SendMessageW(state.tooltip,
               state.statusTooltipRegistered ? TTM_UPDATETIPTEXTW : TTM_ADDTOOLW,
               0, reinterpret_cast<LPARAM>(&tool));
  state.statusTooltipRegistered = true;
}

void setStatus(HWND owner, AppState &state, const std::wstring &message,
               bool isError = false) {
  state.status = message;
  state.statusIsError = isError;
  if (state.statusLabel != nullptr) {
    SetWindowTextW(state.statusLabel, state.status.c_str());
    InvalidateRect(state.statusLabel, nullptr, TRUE);
    updateStatusTooltip(owner, state);
  }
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

  state.tabControl = CreateWindowExW(
      0, WC_TABCONTROLW, L"",
      WS_CHILD | WS_VISIBLE | WS_TABSTOP | TCS_TABS | TCS_SINGLELINE,
      0, 0, 0, 0, window,
      reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdTabBase)),
      instance, nullptr);
  for (int i = 0; i < kTabCount; ++i) {
    TCITEMW item{};
    item.mask = TCIF_TEXT;
    item.pszText = const_cast<wchar_t *>(kTabLabels[i]);
    TabCtrl_InsertItem(state.tabControl, i, &item);
  }
  TabCtrl_SetCurSel(state.tabControl, state.activeTab);

  for (Binding &binding : state.bindings) {
    if (binding.kind != BindingKind::Check && binding.kind != BindingKind::Radio) {
      const DWORD labelStyle = WS_CHILD | WS_VISIBLE | SS_LEFT | SS_ENDELLIPSIS;
      binding.labelWindow = CreateWindowExW(0, L"STATIC", binding.label.c_str(), labelStyle,
                                            0, 0, 0, 0, window, nullptr, instance, nullptr);
    }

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
                                          commonStyle | ES_AUTOHSCROLL | ES_NUMBER,
                                          0, 0, 0, 0, window, nullptr, instance, nullptr);
        break;
      case BindingKind::Choice:
        binding.control = CreateWindowExW(0, L"COMBOBOX", nullptr,
                                          commonStyle | CBS_DROPDOWNLIST | CBS_HASSTRINGS,
                                          0, 0, 0, 0, window, nullptr, instance, nullptr);
        for (const std::wstring &choice : binding.choices)
          SendMessageW(binding.control, CB_ADDSTRING, 0,
                       reinterpret_cast<LPARAM>(choice.c_str()));
        break;
      case BindingKind::Check:
        binding.control = CreateWindowExW(0, L"BUTTON", binding.label.c_str(),
                                          commonStyle | BS_AUTOCHECKBOX,
                                          0, 0, 0, 0, window, nullptr, instance, nullptr);
        break;
      case BindingKind::Radio:
        for (size_t i = 0; i < binding.choices.size(); ++i) {
          const DWORD style = commonStyle | BS_AUTORADIOBUTTON |
                              (i == 0 ? WS_GROUP : 0);
          HWND radio = CreateWindowExW(0, L"BUTTON", binding.choices[i].c_str(),
                                       style, 0, 0, 0, 0, window, nullptr, instance, nullptr);
          binding.extraControls.push_back(radio);
          if (i == 0)
            binding.control = radio;
        }
        break;
      case BindingKind::Static:
        binding.control = CreateWindowExW(0, L"STATIC", binding.staticValue.c_str(),
                                          WS_CHILD | WS_VISIBLE | SS_LEFT | SS_ENDELLIPSIS,
                                          0, 0, 0, 0, window, nullptr, instance, nullptr);
        break;
      }
    }

    if (binding.kind == BindingKind::Radio) {
      for (HWND control : binding.extraControls)
        addTooltip(window, state.tooltip, control, binding.tooltip);
    } else {
      addTooltip(window, state.tooltip, binding.control, binding.tooltip);
    }
  }

  const struct { int id; const wchar_t *label; int width; const wchar_t *tip; } profileButtons[] = {
      {kIdBrowseTarget, L"Browse", 48, L"Choose a target executable."},
      {kIdClearTarget, L"Clear", 38, L"Clear the selected target executable."},
      {kIdOpenTarget, L"Open", 38, L"Show the target executable in File Explorer."},
      {kIdLoadConfig, L"Load", 38, L"Load an INI configuration file."},
      {kIdAddTarget, L"Add", 34, L"Add the current target to this session's profile list."},
  };
  for (const auto &spec : profileButtons) {
    HWND button = CreateWindowExW(0, L"BUTTON", spec.label,
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                  0, 0, 0, 0, window,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(spec.id)),
                                  instance, nullptr);
    state.profileButtons.push_back(button);
    state.profileButtonWidths.push_back(spec.width);
    addTooltip(window, state.tooltip, button, spec.tip);
  }



  const struct { int id; const wchar_t *label; const wchar_t *tip; } footerButtons[] = {
      {kIdOk, L"OK", L"Apply the current configuration and close the panel."},
      {kIdCancel, L"Cancel", L"Close without saving pending changes."},
      {kIdApply, L"Apply", L"Save the current configuration without closing."},
      {kIdAbout, L"About", L"Show project information and current limitations."},
  };
  for (const auto &spec : footerButtons) {
    const DWORD buttonType = spec.id == kIdOk ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON;
    HWND button = CreateWindowExW(0, L"BUTTON", spec.label,
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | buttonType,
                                  0, 0, 0, 0, window,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(spec.id)),
                                  instance, nullptr);
    state.footerButtons.push_back(button);
    addTooltip(window, state.tooltip, button, spec.tip);
  }

  state.statusLabel = CreateWindowExW(
      0, L"STATIC", L"Ready",
      WS_CHILD | WS_VISIBLE | SS_LEFT | SS_ENDELLIPSIS,
      0, 0, 0, 0, window, nullptr, instance, nullptr);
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
  const int bottom = client.bottom - scale(58, state.dpi);
  const int gap = scale(7, state.dpi);
  const int leftWidth = (contentWidth - gap) * 62 / 100;
  const int rightX = margin + leftWidth + gap;

  if (state.activeTab == 0) {
    const int renderingBottom = top + scale(121, state.dpi);
    const int appearanceTop = top + scale(128, state.dpi);
    const int appearanceBottom = top + scale(218, state.dpi);
    const int lowerTop = top + scale(225, state.dpi);
    return {
        {{margin, top, width - margin, renderingBottom}, L"Rendering"},
        {{margin, appearanceTop, width - margin, appearanceBottom}, L"Appearance"},
        {{margin, lowerTop, margin + leftWidth, bottom}, L"Color adjustments"},
        {{rightX, lowerTop, width - margin, bottom}, L"Miscellaneous"},
    };
  }
  if (state.activeTab == 1) {
    const int cardBottom = top + scale(60, state.dpi);
    const int middleTop = top + scale(67, state.dpi);
    const int middleBottom = top + scale(220, state.dpi);
    const int miscTop = top + scale(227, state.dpi);
    const int antiTop = middleTop + scale(95, state.dpi);
    return {
        {{margin, top, width - margin, cardBottom}, L"3Dfx card"},
        {{margin, middleTop, margin + leftWidth, middleBottom}, L"Texturing"},
        {{rightX, middleTop, width - margin, antiTop - scale(7, state.dpi)}, L"Resolution"},
        {{rightX, antiTop, width - margin, middleBottom}, L"Antialiasing (MSAA)"},
        {{margin, miscTop, width - margin, bottom}, L"Miscellaneous"},
    };
  }

  const int videoBottom = top + scale(75, state.dpi);
  const int middleTop = top + scale(82, state.dpi);
  const int middleBottom = top + scale(194, state.dpi);
  const int lowerTop = top + scale(201, state.dpi);
  const int lowerBottom = top + scale(278, state.dpi);
  const int miscTop = top + scale(285, state.dpi);
  return {
      {{margin, top, width - margin, videoBottom}, L"Videocard"},
      {{margin, middleTop, margin + leftWidth, middleBottom}, L"Texturing"},
      {{rightX, middleTop, width - margin, middleBottom}, L"Resolution"},
      {{margin, lowerTop, margin + leftWidth, lowerBottom}, L"Behavior"},
      {{rightX, lowerTop, width - margin, lowerBottom}, L"Antialiasing (MSAA)"},
      {{margin, miscTop, width - margin, bottom}, L"Miscellaneous"},
  };
}

bool splitGroup(const AppState &state, int group) {
  if (state.activeTab == 0)
    return group == 0 || group == 1;
  if (state.activeTab == 1)
    return group == 0 || group == 4;
  return group == 0 || group == 5;
}

int groupRowStep(const AppState &state, int group) {
  if (state.activeTab == 0) {
    if (group == 0) return scale(38, state.dpi);
    if (group == 1) return scale(30, state.dpi);
    if (group == 3) return scale(19, state.dpi);
    return scale(30, state.dpi);
  }
  if (state.activeTab == 1) {
    if (group == 1) return scale(35, state.dpi);
    if (group == 4) return scale(29, state.dpi);
    return scale(30, state.dpi);
  }
  if (group == 1) return scale(36, state.dpi);
  if (group == 2) return scale(27, state.dpi);
  if (group == 3) return scale(25, state.dpi);
  if (group == 5) return scale(33, state.dpi);
  return scale(29, state.dpi);
}

void layoutControls(HWND window, AppState &state) {
  RECT client{};
  GetClientRect(window, &client);
  const int clientWidth = client.right;
  const int clientHeight = client.bottom;
  const int margin = scale(8, state.dpi);
  const int contentWidth = clientWidth - margin * 2;

  // Banner, captioned profile selector, native tabs, reference-sized footer.
  const int profileLabelY = scale(74, state.dpi);
  const int profileFieldY = scale(101, state.dpi);
  const int profileHeight = scale(23, state.dpi);
  const int buttonGap = scale(2, state.dpi);
  int buttonsWidth = 0;
  for (int width : state.profileButtonWidths)
    buttonsWidth += scale(width, state.dpi);
  if (!state.profileButtonWidths.empty())
    buttonsWidth += buttonGap * static_cast<int>(state.profileButtonWidths.size() - 1);
  const int profileGap = scale(4, state.dpi);
  const int profileInset = scale(4, state.dpi);
  const int profileRowWidth = contentWidth - profileInset * 2;
  const int profileFieldWidth = profileRowWidth - buttonsWidth - profileGap;

  for (const Binding &binding : state.bindings) {
    if (binding.tab != -1)
      continue;
    if (binding.labelWindow != nullptr) {
      SetWindowPos(binding.labelWindow, nullptr, margin + scale(6, state.dpi),
                   profileLabelY, contentWidth - scale(12, state.dpi),
                   scale(16, state.dpi), SWP_NOZORDER | SWP_NOACTIVATE);
      ShowWindow(binding.labelWindow, SW_SHOW);
    }
    SetWindowPos(binding.control, nullptr, margin + scale(4, state.dpi),
                 profileFieldY, profileFieldWidth, scale(145, state.dpi),
                 SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(binding.control, SW_SHOW);
  }

  int buttonX = margin + profileInset + profileFieldWidth + profileGap;
  for (size_t i = 0; i < state.profileButtons.size(); ++i) {
    const int buttonWidth = scale(state.profileButtonWidths[i], state.dpi);
    SetWindowPos(state.profileButtons[i], nullptr, buttonX, profileFieldY,
                 buttonWidth, profileHeight, SWP_NOZORDER | SWP_NOACTIVATE);
    buttonX += buttonWidth + buttonGap;
  }

  SetWindowPos(state.tabControl, nullptr, margin, scale(139, state.dpi),
               contentWidth, scale(27, state.dpi), SWP_NOZORDER | SWP_NOACTIVATE);

  const std::vector<PanelGroup> groups = panelGroups(window, state);
  for (const Binding &binding : state.bindings) {
    if (binding.tab < 0)
      continue;
    const BOOL visible = binding.tab == state.activeTab ? TRUE : FALSE;
    if (binding.group < 0 || binding.group >= static_cast<int>(groups.size())) {
      if (binding.labelWindow != nullptr) ShowWindow(binding.labelWindow, SW_HIDE);
      if (binding.control != nullptr) ShowWindow(binding.control, SW_HIDE);
      for (HWND extra : binding.extraControls) ShowWindow(extra, SW_HIDE);
      continue;
    }

    const RECT &group = groups[static_cast<size_t>(binding.group)].rect;
    int x = group.left + scale(8, state.dpi);
    int fieldWidth = group.right - group.left - scale(16, state.dpi);
    if (splitGroup(state, binding.group)) {
      const int columnGap = scale(8, state.dpi);
      const int innerWidth = group.right - group.left - scale(16, state.dpi) - columnGap;
      const int columnWidth = innerWidth / 2;
      x += binding.col * (columnWidth + columnGap);
      fieldWidth = columnWidth;
    }

    const int rowStep = groupRowStep(state, binding.group);
    const int topPad = scale(21, state.dpi);
    const int y = group.top + topPad + binding.row * rowStep;
    if (state.activeTab == 0 && binding.group == 3) {
      // Single-line entries keep the profile paths readable in the narrow
      // right-hand Miscellaneous group without overflowing its lower edge.
      const int rowY = group.top + scale(18, state.dpi) +
                       binding.row * scale(19, state.dpi);
      const int labelWidth = scale(66, state.dpi);
      const int controlX = x + labelWidth + scale(4, state.dpi);
      const int controlWidth = fieldWidth - labelWidth - scale(4, state.dpi);
      if (binding.labelWindow != nullptr) {
        SetWindowPos(binding.labelWindow, nullptr, x, rowY,
                     labelWidth, scale(18, state.dpi),
                     SWP_NOZORDER | SWP_NOACTIVATE);
        ShowWindow(binding.labelWindow, visible);
      }
      const int controlHeight =
          binding.kind == BindingKind::Choice
              ? scale(126, state.dpi)
              : scale(18, state.dpi);
      SetWindowPos(binding.control, nullptr, controlX, rowY,
                   controlWidth, controlHeight, SWP_NOZORDER | SWP_NOACTIVATE);
    } else if (binding.kind == BindingKind::Check) {
      SetWindowPos(binding.control, nullptr, x, y, fieldWidth,
                   scale(18, state.dpi), SWP_NOZORDER | SWP_NOACTIVATE);
    } else if (binding.kind == BindingKind::Radio) {
      const int count = static_cast<int>(binding.extraControls.size());
      const int radioWidth = count > 0 ? fieldWidth / count : fieldWidth;
      for (int i = 0; i < count; ++i) {
        SetWindowPos(binding.extraControls[static_cast<size_t>(i)], nullptr,
                     x + i * radioWidth, y, radioWidth, scale(20, state.dpi),
                     SWP_NOZORDER | SWP_NOACTIVATE);
        ShowWindow(binding.extraControls[static_cast<size_t>(i)], visible);
      }
    } else {
      const int labelHeight = scale(12, state.dpi);
      const int controlOffset = scale(13, state.dpi);
      if (binding.labelWindow != nullptr) {
        SetWindowPos(binding.labelWindow, nullptr, x, y, fieldWidth, labelHeight,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        ShowWindow(binding.labelWindow, visible);
      }
      const int controlHeight =
          binding.kind == BindingKind::Choice
              ? scale(126, state.dpi)
              : scale(18, state.dpi);
      SetWindowPos(binding.control, nullptr, x, y + controlOffset,
                   fieldWidth, controlHeight, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    if (binding.control != nullptr) ShowWindow(binding.control, visible);
    for (HWND extra : binding.extraControls) ShowWindow(extra, visible);
  }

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
  if (state.statusLabel != nullptr) {
    SetWindowPos(state.statusLabel, nullptr, margin, clientHeight - scale(53, state.dpi),
                 contentWidth, scale(17, state.dpi),
                 SWP_NOZORDER | SWP_NOACTIVATE);
  }
  InvalidateRect(window, nullptr, TRUE);
}



std::vector<std::wstring> readControls(AppState &state, HWND *invalidControl = nullptr,
                                       int *invalidTab = nullptr) {
  if (invalidControl != nullptr)
    *invalidControl = nullptr;
  if (invalidTab != nullptr)
    *invalidTab = -1;
  std::vector<std::wstring> warnings;
  for (Binding &binding : state.bindings) {
    switch (binding.kind) {
    case BindingKind::Text:
      if (binding.text != nullptr)
        *binding.text = narrow(windowText(binding.control));
      break;
    case BindingKind::Number: {
      if (binding.number == nullptr)
        break;
      const std::wstring valueText = windowText(binding.control);
      char *end = nullptr;
      const std::string value = narrow(valueText);
      const long parsed = std::strtol(value.c_str(), &end, 10);
      if (end == value.c_str() || *end != '\0' || parsed < binding.minValue ||
          parsed > binding.maxValue) {
        warnings.push_back(binding.label + L": enter a value from " +
                           std::to_wstring(binding.minValue) + L" to " +
                           std::to_wstring(binding.maxValue) + L".");
        if (invalidControl != nullptr && *invalidControl == nullptr) {
          *invalidControl = binding.control;
          if (invalidTab != nullptr)
            *invalidTab = binding.tab;
        }
      } else {
        *binding.number = static_cast<int>(parsed);
      }
      break;
    }
    case BindingKind::Choice:
      if (binding.number != nullptr) {
        const int selected = static_cast<int>(SendMessageW(binding.control, CB_GETCURSEL, 0, 0));
        if (selected >= 0 && selected < static_cast<int>(binding.choices.size()))
          *binding.number = selected;
      }
      break;
    case BindingKind::Check:
      if (binding.number != nullptr)
        *binding.number = SendMessageW(binding.control, BM_GETCHECK, 0, 0) == BST_CHECKED ? 1 : 0;
      break;
    case BindingKind::Radio:
      if (binding.number != nullptr) {
        for (size_t i = 0; i < binding.extraControls.size(); ++i) {
          if (SendMessageW(binding.extraControls[i], BM_GETCHECK, 0, 0) == BST_CHECKED) {
            const int selected = static_cast<int>(i);
            *binding.number = binding.reverseRadioValues
                                  ? static_cast<int>(binding.extraControls.size()) - 1 - selected
                                  : selected;
            break;
          }
        }
      }
      break;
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
        const std::wstring current = widen(*binding.text);
        if (binding.tab == -1) {
          const LRESULT found = SendMessageW(binding.control, CB_FINDSTRINGEXACT,
                                             static_cast<WPARAM>(-1),
                                             reinterpret_cast<LPARAM>(current.c_str()));
          if (!current.empty() && found == CB_ERR) {
            SendMessageW(binding.control, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(current.c_str()));
            SendMessageW(binding.control, CB_SETCURSEL,
                         SendMessageW(binding.control, CB_GETCOUNT, 0, 0) - 1, 0);
          } else if (found != CB_ERR) {
            SendMessageW(binding.control, CB_SETCURSEL, found, 0);
          } else {
            SetWindowTextW(binding.control, L"");
          }
        } else {
          SetWindowTextW(binding.control, current.c_str());
        }
      }
      break;
    case BindingKind::Number:
      if (binding.number != nullptr)
        SetWindowTextW(binding.control, std::to_wstring(*binding.number).c_str());
      break;
    case BindingKind::Choice:
      if (binding.number != nullptr)
        SendMessageW(binding.control, CB_SETCURSEL,
                     static_cast<WPARAM>(*binding.number), 0);
      break;
    case BindingKind::Check:
      if (binding.number != nullptr)
        SendMessageW(binding.control, BM_SETCHECK,
                     *binding.number != 0 ? BST_CHECKED : BST_UNCHECKED, 0);
      break;
    case BindingKind::Radio:
      if (binding.number != nullptr) {
        const int selected = binding.reverseRadioValues
                                 ? static_cast<int>(binding.extraControls.size()) - 1 - *binding.number
                                 : *binding.number;
        for (size_t i = 0; i < binding.extraControls.size(); ++i)
          SendMessageW(binding.extraControls[i], BM_SETCHECK,
                       static_cast<int>(i) == selected ? BST_CHECKED : BST_UNCHECKED, 0);
      }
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
  if (state.tabControl != nullptr)
    TabCtrl_SetCurSel(state.tabControl, tab);
  layoutControls(window, state);
}



void drawText(HDC hdc, const std::wstring &text, const RECT &rect, COLORREF color, UINT flags) {
  SetTextColor(hdc, color);
  SetBkMode(hdc, TRANSPARENT);
  DrawTextW(hdc, text.c_str(), static_cast<int>(text.size()),
            const_cast<RECT *>(&rect), flags);
}

void drawBanner(HDC hdc, const RECT &client, const AppState &state) {
  RECT banner{0, 0, client.right, scale(75, state.dpi)};
  const int width = banner.right;
  const int height = banner.bottom;
  if (width <= 0 || height <= 0)
    return;

  const Palette colors = palette(state.highContrast);
  const std::wstring wordmark = L"OpenVoodoo";
  if (state.highContrast) {
    FillRect(hdc, &banner, state.backgroundBrush);
    HPEN border = CreatePen(PS_SOLID, 1, colors.border);
    const HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, border));
    const HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, banner.left, banner.top, banner.right, banner.bottom);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(border);
    HFONT font = CreateFontW(scale(35, state.dpi), 0, 0, 0, FW_BOLD, FALSE, FALSE,
                             FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    const HFONT oldFont = static_cast<HFONT>(SelectObject(hdc, font));
    drawText(hdc, wordmark, banner, colors.text, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, oldFont);
    DeleteObject(font);
    return;
  }

  // Warm amber/orange gradient and restrained geometric texture: an original
  // OpenVoodoo header that follows the reference's proportions without copying
  // dgVoodoo's logo or artwork.
  for (int x = 0; x < width; ++x) {
    const double t = width > 1 ? static_cast<double>(x) / (width - 1) : 0.0;
    const int red = static_cast<int>(184 + (245 - 184) * t);
    const int green = static_cast<int>(74 + (150 - 74) * t);
    const int blue = static_cast<int>(12 + (20 - 12) * t);
    HBRUSH strip = CreateSolidBrush(RGB(red, green, blue));
    RECT column{x, 0, x + 1, height};
    FillRect(hdc, &column, strip);
    DeleteObject(strip);
  }

  for (int i = 0; i < 9; ++i) {
    const int x = (i * 79 + 23) % (width + 50) - 25;
    const int y = 8 + (i * 29) % (height - 8);
    const int radius = 18 + (i % 3) * 9;
    HPEN pen = CreatePen(PS_SOLID, scale(2, state.dpi),
                         i % 2 == 0 ? RGB(255, 190, 55) : RGB(142, 57, 12));
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Ellipse(hdc, x - radius, y - radius, x + radius, y + radius);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(pen);
  }

  HFONT font = CreateFontW(scale(35, state.dpi), 0, 0, 0, FW_BOLD, FALSE, FALSE,
                           FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                           CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
  HFONT oldFont = static_cast<HFONT>(SelectObject(hdc, font));
  RECT shadow = banner;
  OffsetRect(&shadow, 1, scale(2, state.dpi));
  drawText(hdc, wordmark, shadow, RGB(116, 43, 4),
           DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  drawText(hdc, wordmark, banner, RGB(255, 221, 103),
           DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  SelectObject(hdc, oldFont);
  DeleteObject(font);
}

void drawGroups(HWND window, HDC hdc, const AppState &state) {
  const std::vector<PanelGroup> groups = panelGroups(window, state);
  for (const PanelGroup &group : groups) {
    RECT rect = group.rect;
    DrawEdge(hdc, &rect, EDGE_ETCHED, BF_RECT);
    RECT title{rect.left + scale(7, state.dpi), rect.top - scale(1, state.dpi),
               rect.right - scale(7, state.dpi), rect.top + scale(16, state.dpi)};
    SIZE extent{};
    GetTextExtentPoint32W(hdc, group.title,
                          static_cast<int>(std::wcslen(group.title)), &extent);
    RECT mask{title.left - scale(2, state.dpi), rect.top - scale(1, state.dpi),
              title.left + extent.cx + scale(7, state.dpi), title.bottom};
    FillRect(hdc, &mask, state.backgroundBrush);
    const Palette colors = palette(state.highContrast);
    drawText(hdc, group.title, title, colors.text, DT_LEFT | DT_SINGLELINE);
  }
}

void paint(HWND window, AppState &state) {
  PAINTSTRUCT paintInfo{};
  HDC hdc = BeginPaint(window, &paintInfo);
  RECT client{};
  GetClientRect(window, &client);
  FillRect(hdc, &client, state.backgroundBrush);

  drawBanner(hdc, client, state);

  const int margin = scale(8, state.dpi);
  RECT profileFrame{margin, scale(77, state.dpi),
                    client.right - margin, scale(132, state.dpi)};
  DrawEdge(hdc, &profileFrame, EDGE_ETCHED, BF_RECT);
  drawGroups(window, hdc, state);
  EndPaint(window, &paintInfo);
}



bool saveCurrentSettings(HWND window, AppState &state) {
  HWND invalidControl = nullptr;
  int invalidTab = -1;
  state.notices = readControls(state, &invalidControl, &invalidTab);
  if (!state.notices.empty()) {
    setStatus(window, state, state.notices.front(), true);
    if (invalidControl != nullptr) {
      if (invalidTab >= 0 && invalidTab != state.activeTab)
        setActiveTab(window, state, invalidTab);
      SetFocus(invalidControl);
      SendMessageW(invalidControl, EM_SETSEL, 0, -1);
    }
    return false;
  }

  std::vector<std::string> errors;
  const std::string path = state.settings.configPath;
  if (ov::panel::saveSettings(path, state.settings, &errors)) {
    state.dirty = false;
    state.notices.clear();
    setStatus(window, state, L"Saved configuration: " + widen(path));
    return true;
  }

  state.notices = convertMessages(errors);
  setStatus(window, state,
            state.notices.empty() ? L"Configuration was not saved." : state.notices.front(),
            true);
  std::wstring details = L"Configuration was not saved.\n";
  for (const std::wstring &notice : state.notices)
    details += L"\n" + notice;
  MessageBoxW(window, details.c_str(), L"OpenVoodoo configuration", MB_OK | MB_ICONWARNING);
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
    state.notices = convertMessages(warnings);
    setStatus(window, state, L"Could not load: " + selected, true);
    return;
  }

  state.settings = loaded;
  state.dirty = false;
  state.notices = convertMessages(warnings);
  const std::wstring loadedStatus =
      warnings.empty()
          ? L"Loaded: " + selected
          : L"Loaded with " + std::to_wstring(warnings.size()) + L" warning(s): " +
                state.notices.front();
  setStatus(window, state, loadedStatus, !warnings.empty());
  state.updatingControls = true;
  writeControls(state);
  state.updatingControls = false;
  state.dirty = false;
  refreshSystemColors(window, state);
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
    SendMessageW(state->tooltip, TTM_SETMAXTIPWIDTH, 0, scale(420, state->dpi));
    refreshSystemColors(window, *state);
    populateBindings(*state);
    createControls(window, *state);
    state->updatingControls = true;
    writeControls(*state);
    state->updatingControls = false;
    state->dirty = false;
    layoutControls(window, *state);
    setStatus(window, *state, L"Ready");
    return 0;
  }
  case WM_NOTIFY:
    if (state != nullptr && lParam != 0) {
      const auto *header = reinterpret_cast<const NMHDR *>(lParam);
      if (header->hwndFrom == state->tabControl && header->code == TCN_SELCHANGE) {
        setActiveTab(window, *state, TabCtrl_GetCurSel(state->tabControl));
        return 0;
      }
    }
    break;
  case WM_COMMAND: {
    if (state == nullptr)
      break;
    const int command = LOWORD(wParam);
    if (state->updatingControls &&
        (HIWORD(wParam) == CBN_SELCHANGE || HIWORD(wParam) == EN_CHANGE ||
         HIWORD(wParam) == CBN_EDITCHANGE || HIWORD(wParam) == BN_CLICKED))
      return 0;
    if (command == kIdNextTab || command == kIdPrevTab) {
      const int step = command == kIdNextTab ? 1 : kTabCount - 1;
      setActiveTab(window, *state, (state->activeTab + step) % kTabCount);
      return 0;
    }
    if (HIWORD(wParam) == CBN_SELCHANGE) {
      state->notices = readControls(*state);
      state->dirty = true;
      if (state->notices.empty())
        setStatus(window, *state, L"Unsaved changes — press Apply to save.");
      else
        setStatus(window, *state, state->notices.front(), true);
      return 0;
    }
    if (command == kIdBrowseTarget) {
      static const wchar_t filter[] = L"Applications (*.exe)\0*.exe\0All files (*.*)\0*.*\0\0";
      std::wstring selected;
      if (chooseFile(window, filter, L"Select target executable", &selected)) {
        SetWindowTextW(state->profileCombo, selected.c_str());
        state->settings.targetExecutable = narrow(selected);
        state->dirty = true;
        state->notices.clear();
        setStatus(window, *state, L"Target selected. Apply to save.");
      }
      InvalidateRect(window, nullptr, TRUE);
      return 0;
    }
    if (command == kIdClearTarget) {
      SetWindowTextW(state->profileCombo, L"");
      state->settings.targetExecutable.clear();
      state->dirty = true;
      state->notices.clear();
      setStatus(window, *state, L"Target cleared. Apply to save.");
      return 0;
    }
    if (command == kIdOpenTarget) {
      const std::wstring selected = windowText(state->profileCombo);
      const bool opened = openInExplorer(selected, true);
      setStatus(window, *state,
                opened ? L"Opened target location"
                       : L"Select an existing target executable first",
                !opened);
      return 0;
    }
    if (command == kIdLoadConfig) {
      loadConfigFile(window, *state);
      return 0;
    }
    if (command == kIdAddTarget) {
      const std::wstring selected = windowText(state->profileCombo);
      if (selected.empty()) {
        setStatus(window, *state, L"Enter or browse to a target before adding it", true);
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
        state->dirty = true;
        setStatus(window, *state, L"Target added to this session's profile list. Apply to save.");
      }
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
      if (state->dirty) {
        const int discard = MessageBoxW(
            window, L"You have unsaved changes. Discard them?",
            L"OpenVoodoo configuration", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
        if (discard != IDYES)
          return 0;
      }
      DestroyWindow(window);
      return 0;
    }
    if (command == kIdAbout) {
      const std::wstring about = L"OpenVoodoo " + widen(ov_version()) +
          L"\nAn open compatibility layer for legacy graphics APIs.\n\n" + limitationTooltip();
      MessageBoxW(window, about.c_str(), L"About OpenVoodoo", MB_OK | MB_ICONINFORMATION);
      return 0;
    }
    if (HIWORD(wParam) == EN_CHANGE || HIWORD(wParam) == BN_CLICKED ||
        HIWORD(wParam) == CBN_EDITCHANGE) {
      state->dirty = true;
      setStatus(window, *state, L"Unsaved changes — press Apply to save.");
      return 0;
    }
    break;
  }
  case WM_CTLCOLORLISTBOX: {
    if (state == nullptr)
      break;
    HDC hdc = reinterpret_cast<HDC>(wParam);
    const Palette colors = palette(state->highContrast);
    SetTextColor(hdc, colors.text);
    SetBkMode(hdc, OPAQUE);
    SetBkColor(hdc, colors.field);
    return reinterpret_cast<LRESULT>(state->fieldBrush);
  }
  case WM_CTLCOLORSTATIC: {
    if (state == nullptr)
      break;
    HDC hdc = reinterpret_cast<HDC>(wParam);
    const HWND control = reinterpret_cast<HWND>(lParam);
    const Palette colors = palette(state->highContrast);
    bool profileCaption = false;
    for (const Binding &binding : state->bindings) {
      if (binding.tab == -1 && binding.labelWindow == control) {
        profileCaption = true;
        break;
      }
    }
    SetTextColor(hdc, control == state->statusLabel && state->statusIsError
                          ? colors.errorText : colors.text);
    SetBkMode(hdc, profileCaption ? OPAQUE : TRANSPARENT);
    SetBkColor(hdc, colors.background);
    return reinterpret_cast<LRESULT>(state->backgroundBrush);
  }
  case WM_CTLCOLORBTN: {
    if (state == nullptr)
      break;
    HDC hdc = reinterpret_cast<HDC>(wParam);
    const Palette colors = palette(state->highContrast);
    SetTextColor(hdc, colors.text);
    SetBkMode(hdc, TRANSPARENT);
    SetBkColor(hdc, colors.background);
    return reinterpret_cast<LRESULT>(state->backgroundBrush);
  }
  case WM_CTLCOLOREDIT: {
    if (state == nullptr)
      break;
    HDC hdc = reinterpret_cast<HDC>(wParam);
    const Palette colors = palette(state->highContrast);
    SetTextColor(hdc, colors.text);
    SetBkMode(hdc, OPAQUE);
    SetBkColor(hdc, colors.field);
    return reinterpret_cast<LRESULT>(state->fieldBrush);
  }


  case WM_SETTINGCHANGE:
  case kWmThemeChanged:
    if (state != nullptr)
      refreshSystemColors(window, *state);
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
      if (state->fieldBrush != nullptr)
        DeleteObject(state->fieldBrush);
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
  controls.dwICC = ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES | ICC_TAB_CLASSES;
  InitCommonControlsEx(&controls);

  WNDCLASSW windowClass{};
  windowClass.lpfnWndProc = windowProc;
  windowClass.hInstance = instance;
  windowClass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
  windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_3DFACE + 1);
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
