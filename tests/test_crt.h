#pragma once

// MSVC run-time checks (/RTC1) and buffer-security failures open a modal
// dialog when no debugger is attached, which stalls headless CI. Route them to
// stderr so the failing check and its function name appear in the job log.
#if defined(_MSC_VER)
#include <crtdbg.h>

namespace ovtest {

inline void configureCrtReporting() {
  _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
  _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
  _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
  _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
  // abort() otherwise asks Windows Error Reporting to show a dialog, which
  // blocks an unattended CTest run instead of failing it.
  _set_abort_behavior(0, _WRITE_ABORT_MSG);
  _set_error_mode(_OUT_TO_STDERR);
}

} // namespace ovtest

#else

namespace ovtest {

inline void configureCrtReporting() {}

} // namespace ovtest

#endif
