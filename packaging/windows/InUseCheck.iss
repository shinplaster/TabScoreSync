// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Shin-plaster

// Pascal Script helper (included into the [Code] section) that tells whether a file is in use.
//
// A DLL that a DAW has loaded cannot be overwritten or deleted. This opens the file for writing with
// no sharing, which fails while any process has it open or has it mapped as a program image (a loaded
// plug-in); nothing is written, truncated or renamed, and the file is closed again at once. The DAW is
// never touched.

const
  GENERIC_WRITE = $40000000;
  OPEN_EXISTING = 3;
  ERROR_ACCESS_DENIED = 5;
  ERROR_SHARING_VIOLATION = 32;
  ERROR_USER_MAPPED_FILE = 1224;

function InUseCreateFile(lpFileName: String; dwDesiredAccess: Cardinal; dwShareMode: Cardinal;
  lpSecurityAttributes: Longint; dwCreationDisposition: Cardinal; dwFlagsAndAttributes: Cardinal;
  hTemplateFile: Longint): Longint;
  external 'CreateFileW@kernel32.dll stdcall';

function InUseCloseHandle(hObject: Longint): Integer;
  external 'CloseHandle@kernel32.dll stdcall';

// True if the file exists and cannot be opened exclusively for writing because it is in use.
function IsFileInUse(const FileName: String): Boolean;
var
  Handle: Longint;
  ErrorCode: Integer;
begin
  Result := False;
  if not FileExists(FileName) then
    Exit;
  Handle := InUseCreateFile(FileName, GENERIC_WRITE, 0, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
  if Handle = -1 then
  begin
    ErrorCode := DLLGetLastError();
    // Any other error (for example a missing right) is left to Setup, which reports it itself.
    Result := (ErrorCode = ERROR_SHARING_VIOLATION) or (ErrorCode = ERROR_USER_MAPPED_FILE)
      or (ErrorCode = ERROR_ACCESS_DENIED);
  end
  else
    InUseCloseHandle(Handle);
end;
