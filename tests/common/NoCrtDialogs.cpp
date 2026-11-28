// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Linked into every test executable: on Windows, a failed CRT or STL check (a debug assertion such as "vector
// subscript out of range", an invalid parameter, abort()) must fail the run with a message on stderr instead of
// opening a modal dialog that waits for a click on the desktop (and blocks an unattended run). Catch2 reports the
// resulting SIGABRT with the name of the running test case.

#if defined(_WIN32)

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <crtdbg.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <initializer_list>

namespace
{

void reportInvalidParameter(const wchar_t* expression, const wchar_t* function, const wchar_t* file, unsigned int line,
                            std::uintptr_t)
{
    std::fwprintf(stderr, L"CRT invalid parameter: %ls in %ls (%ls:%u)\n", expression != nullptr ? expression : L"?",
                  function != nullptr ? function : L"?", file != nullptr ? file : L"?", line);
    std::fflush(stderr);
    std::abort();
}

struct NoCrtDialogs
{
    NoCrtDialogs()
    {
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#if defined(_DEBUG)
        for (const int type : {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT})
        {
            _CrtSetReportMode(type, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
            _CrtSetReportFile(type, _CRTDBG_FILE_STDERR);
        }
#endif
        _set_invalid_parameter_handler(reportInvalidParameter);
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    }
};

const NoCrtDialogs noCrtDialogs;

} // namespace

#endif
