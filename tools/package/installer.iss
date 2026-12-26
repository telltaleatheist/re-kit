; A launcher's Windows installer for players (docs/make-a-launcher.md, 13): Inno Setup (jrsoftware.org, free). installer.py makes one
; .iss of it: the family's names in front (#define FamilyName and so on, from family.json and packaging/packaging.json), and the
; family's own steps (packaging/installer-extra.iss) where a line here says ";@ <their name>". Then
;   iscc /DAppVersion=<version> /DDist=<the package folder> /O<out dir> <that .iss>
; It installs to the family's folder: the user's own Programs\<name> by default ("only for me"), or Program Files\<name> for all
; users (one folder holding the launcher and a subfolder per game, program and install\ together, so a game installed on its own and
; by the launcher are one copy). With a Start-menu shortcut (a desktop one ticked by default) and an uninstaller. The launcher
; writes nothing there: the player's settings, saves and logs live in %APPDATA%\<name>, the games it downloads in
; %LOCALAPPDATA%\<name>\games (or where the player put them); the uninstaller leaves both alone. No file of an original game is in
; the installer.
;
; This launcher's own registration in the other install mode (all users / only for me) is taken over, so a player has one
; launcher; an all-users Setup elevated by another account's password reads and writes that account's own copy and family
; record. Every step is logged (SetupLogging: %TEMP%\Setup Log <date>.txt).
; For checks: /DLauncherAppId=<guid> (no braces) stands in for the real one; /DFailForTest makes the install fail after its files.
; A twin (a check's stand-in AppId) also takes /DTwin=<word>: its shortcuts, the family record and the update folder
; it knows get names no player's install has ("<shortcut> <word>", <record>-<word>.txt), so a check never
; touches the player's own launcher. All or none: a stand-in AppId without /DTwin is refused.
; A twin also takes /DFamilyRootStandIn=<scratch>: its default folders are <scratch>\userpf\<name> (only for me)
; and <scratch>\commonpf\<name> (all users), chosen by the same logic as the real ones, and it refuses to install
; into or under the real ones, so a check never lands on a player's launcher. The real AppId refuses the define.

#ifndef AppVersion
  #define AppVersion "dev"
#endif
#ifndef Dist
  #error Give /DDist=<the package folder> (package.cmd does).
#endif
#ifndef LauncherAppId
  #define LauncherAppId RealAppId
#endif
;@ defines
#if (LauncherAppId == RealAppId) != !Defined(Twin)
  #error A stand-in /DLauncherAppId goes with /DTwin=<word>, and /DTwin only with a stand-in AppId.
#endif
#if Defined(Twin) != Defined(FamilyRootStandIn)
  #error /DFamilyRootStandIn=<scratch> goes with /DTwin (a twin's default folders), and never with the real AppId.
#endif

; The launcher's Chromium: the name of its folder, chromium-<version>.
#define ChromiumFound FindFirst(AddBackslash(Dist) + "chromium-*", faDirectory)
#if !ChromiumFound
  #error No chromium-<version> folder in Dist.
#endif
#define Chromium FindGetFileName(ChromiumFound)
; Chromium's oldest Windows: also the games list's `needs` (next_offer.py reads it here). A twin may take another, to be refused.
#ifndef MinWindows
  #define MinWindows "10.0.17763"
#elif !Defined(Twin)
  #error /DMinWindows is for a twin.
#endif
#define MinWindowsName "Windows 10 version 1809"
#ifndef OlderWindowsWords
  #define OlderWindowsWords ""
#endif

; A text in [Code]'s Pascal strings (the apostrophe doubled), and in a {cm:...} (its comma is no separator).
#define Pas(str S) StringChange(S, "'", "''")
#define Cm(str S) StringChange(S, ",", "%2c")
#ifdef Twin
  #define Shortcut ShortcutName + " " + Twin
  #define ReadmeShortcut Shortcut + " - Read me"
  #define RootRecordName RootRecordStem + "-" + Twin + RootRecordEnd
  #define UpdateFolder UpdateFolderName + "-" + Twin
  #define ReopenHidden "--hidden --nosound"
#else
  #define Shortcut ShortcutName
  #define ReadmeShortcut ShortcutName + " - Read me"
  #define RootRecordName RootRecordStem + RootRecordEnd
  ; Where every launcher downloads its update's Setup before starting it (sdl_update.cpp)
  #define UpdateFolder UpdateFolderName
  #define ReopenHidden ""
#endif
;@ names

[Setup]
; The same AppId every version: a new installer upgrades this install in place.
AppId={{{#LauncherAppId}}
AppName={#LauncherName}
AppVersion={#AppVersion}
AppVerName={#LauncherName} {#AppVersion}
AppPublisher={#Publisher}
AppComments={#About}
; The family's folder (DefaultDir); an upgrade of this AppId goes where it is.
DefaultDirName={code:DefaultDir}
; The folder page every time, an upgrade's too (the default hides it there),
; offering the folder already installed to.
DisableDirPage=no
DefaultGroupName={#FamilyName}
DisableProgramGroupPage=yes
; "Only for me" by default (the user's own Programs folder, no administrator rights); "all users" (Program Files)
; in the first dialog. An upgrade keeps the mode it was installed in.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; An older Windows is refused before anything else (exit code 1), in the words of WindowsVersionNotSupported below.
MinVersion={#MinWindows}
SetupIconFile={#IconFile}
UninstallDisplayIcon={app}\{#Program}.exe
UninstallDisplayName={#LauncherName}
#ifdef Small
; /DSmall: the package without Chromium's own files (package.cmd): only over a launcher that has them (ChromiumLacks).
OutputBaseFilename={#Stem}{#AppVersion}-windows-setup-small
#else
OutputBaseFilename={#Stem}{#AppVersion}-windows-setup
#endif
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
SetupLogging=yes
#if FileExists(AddBackslash(Dist) + "LICENSE.txt")
LicenseFile={#Dist}\LICENSE.txt
#endif

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
; Never portable: the zip's portable.txt (and any user-data) stays out of the Setup (rekit/portable.h).
; BT-207: the launcher itself last, so a Setup stopped part way (a shutdown) leaves the old one, which updates again.
Source: "{#Dist}\*"; DestDir: "{app}"; Excludes: "\portable.txt,\user-data,\{#Program}.exe"; Flags: ignoreversion recursesubdirs createallsubdirs
#ifdef FailForTest
Source: "{#Dist}\README.txt"; DestDir: "{app}"; DestName: "fail-for-test.txt"; BeforeInstall: FailForTest
#endif
Source: "{#Dist}\{#Program}.exe"; DestDir: "{app}"; Flags: ignoreversion
#ifdef Small
Source: "{#Dist}\{#Chromium}\chromium-files.txt"; Flags: dontcopy
#endif

[Icons]
; Its window is another program's: the same id as the window's (page_launcher.cpp, app_id), or a pinned launcher and
; its open window are two taskbar buttons.
Name: "{autoprograms}\{#Shortcut}"; Filename: "{app}\{#Program}.exe"; WorkingDir: "{app}"; Comment: "{#ShortcutComment}"; AppUserModelID: "{#Program}"
Name: "{autoprograms}\{#ReadmeShortcut}"; Filename: "{app}\README.txt"
Name: "{autodesktop}\{#Shortcut}"; Filename: "{app}\{#Program}.exe"; WorkingDir: "{app}"; Comment: "{#ShortcutComment}"; AppUserModelID: "{#Program}"; Tasks: desktopicon

[Run]
; ReopenHidden: a twin's launcher is hidden, as one with its window looks for the games installed on this computer.
Filename: "{app}\{#Program}.exe"; Parameters: "{#ReopenHidden}"; Description: "{cm:LaunchProgram,{#Cm(Shortcut)}}"; Flags: nowait postinstall skipifsilent
; The launcher's own update: it runs this Setup with /SILENT /RELAUNCH, so no page and no Launch box; the
; launcher opens again here, as the user who started the update (an all-users Setup runs elevated). The Setup a
; launcher starts at its exit opens it only when a start came while it ran (/REOPENIF, that start's note).
Filename: "{app}\{#Program}.exe"; Parameters: "--after-update {#ReopenHidden}"; Flags: nowait postinstall runasoriginaluser; Check: OpenAgain

[UninstallDelete]
; Only what the installer put in {app}: the games' own subfolders there (each game's program and install\, put by
; the launcher or by the game's own Setup) stay, and so does the folder then; %APPDATA%\<name> stays too.
Type: dirifempty; Name: "{app}"

[Messages]
WindowsVersionNotSupported=This launcher needs {#MinWindowsName} or later. Nothing was changed.{#OlderWindowsWords}
UninstalledAll=%1 was removed from your computer.%n%n{#Kept} are kept in %APPDATA%\{#FamilyName}, and the games the launcher downloaded in %LOCALAPPDATA%\{#FamilyName}\games. Delete those folders to remove them too.

[Code]
const
  OwnKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{{#LauncherAppId}}_is1';
;@ consts
  { The family folder's record (DESIGN.md, The family folder): where the games and the launcher go by
    default, the last install's pick. UTF-8 key=value lines: root=, scope=user|all, by=, at=. }
  RootRecord = '{userappdata}\{#Pas(FamilyName)}\{#Pas(RootRecordName)}';
  OldWait = 120;  { half-seconds for another uninstaller to finish }

var
;@ vars
  Notes: String;        { said on the last page }

procedure Say(const S: String);
begin
  Log('{#Pas(LauncherName)} Setup: ' + S);
end;

procedure Note(const S: String);
begin
  Say(S);
  if Notes <> '' then Notes := Notes + #13#10#13#10;
  Notes := Notes + S;
end;

// The launcher's own update asked to be opened again (/RELAUNCH, sdl_update.cpp), in a silent run only.
function RelaunchAsked: Boolean;
var
  I: Integer;
begin
  Result := False;
  if not WizardSilent then Exit;
  for I := 1 to ParamCount do
    if CompareText(ParamStr(I), '/RELAUNCH') = 0 then Result := True;
end;

// Started by a launcher at its exit (/AFTEREXIT), in a silent run only.
function AfterExit: Boolean;
var
  I: Integer;
begin
  Result := False;
  if not WizardSilent then Exit;
  for I := 1 to ParamCount do
    if CompareText(ParamStr(I), '/AFTEREXIT') = 0 then Result := True;
end;

// A start of the launcher came while this Setup ran: it left /REOPENIF's note and quit. Taken once.
function ReopenAsked: Boolean;
var
  ReopenNote: String;
begin
  Result := False;
  if not WizardSilent then Exit;
#ifdef NoReopen
  Exit;  { the check's break: the note never taken }
#endif
  ReopenNote := ExpandConstant('{param:REOPENIF|}');
  if (ReopenNote = '') or not FileExists(ReopenNote) then Exit;
  DeleteFile(ReopenNote);
  Say('a start of the launcher came while this Setup ran: it opens again');
  Result := True;
end;

function OpenAgain: Boolean;
begin
  Result := RelaunchAsked or ReopenAsked;
end;

// Started by a launcher's own update: this Setup run from the folder every launcher downloads its update into,
// %TEMP%\{#UpdateFolder}, with this AppId already installed. A player never opens a Setup there, so its pages are skipped and
// the install goes to the copy's own folder and scope; the launcher opens again at the end. A launcher that asks for this
// itself uses /SILENT /RELAUNCH. Run from anywhere else (Downloads), every page shows.
var
  LauncherUpdateKnown, LauncherUpdateIs: Boolean;
function LauncherUpdate(): Boolean;
var
  Dir, Temp: String;
begin
  if not LauncherUpdateKnown then begin
    LauncherUpdateKnown := True;
    Dir := RemoveBackslash(ExtractFileDir(ExpandConstant('{srcexe}')));
    Temp := RemoveBackslash(GetTempDir());
    LauncherUpdateIs := (CompareText(ExtractFileName(Dir), '{#Pas(UpdateFolder)}') = 0) and
                        ((CompareText(ExtractFileDir(Dir), Temp) = 0) or (CompareText(ExtractFileName(ExtractFileDir(Dir)), 'Temp') = 0)) and
                        (RegKeyExists(HKCU, OwnKey) or RegKeyExists(HKLM, OwnKey));
    if LauncherUpdateIs then Say('started by a launcher''s update (' + Dir + ', this launcher installed): no pages');
  end;
  Result := LauncherUpdateIs;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := LauncherUpdate();
end;

function HiveName(Root: Integer): String;
begin
  if Root = HKCU then Result := 'HKCU' else if Root = HKU then Result := 'HKU' else Result := 'HKLM';
end;

// The account that started this Setup, when it is not this one (over the shoulder): a standard user who
// types an administrator's name and password gets an all-users Setup run as that administrator, whose HKCU and
// userappdata are not the player's. ExecAsOriginalUser runs as the player: whoami's SID comes back through a file in
// a fresh folder under commonappdata (Users may create files there), the player's %APPDATA% from their own registry.
// The same account, or one it can't tell (Run as administrator: the original user is this one too): nothing changes,
// logged.
var
  StarterKnown: Boolean;
  StarterSid, StarterAppData, StarterSwap: String;

function CoCreateGuid(var Guid: TGUID): Integer; external 'CoCreateGuid@ole32.dll stdcall';

// A fresh GUID, '' if none: the hand-off folder's name, so no other local user can know it beforehand.
function NewGuid(): String;
var
  G: TGUID;
  I: Integer;
begin
  Result := '';
  if CoCreateGuid(G) <> 0 then exit;
  Result := Format('%.8x-%.4x-%.4x-', [G.D1, G.D2, G.D3]);
  for I := 0 to 7 do begin
    Result := Result + Format('%.2x', [G.D4[I]]);
    if I = 1 then Result := Result + '-';
  end;
end;

// A local account's SID (S-1-5-21-<digits and dashes>), or ''.
function AccountSid(const S: String): String;
var
  I: Integer;
begin
  Result := '';
  if (Length(S) < 12) or (Copy(S, 1, 9) <> 'S-1-5-21-') then exit;
  for I := 10 to Length(S) do
    if not (((S[I] >= '0') and (S[I] <= '9')) or (S[I] = '-')) then exit;
  Result := S;
end;

// whoami /user /fo csv /nh: one line, "name","S-1-5-21-...". Anything else (more lines, no such SID): ''.
function SidOf(const Text: String): String;
var
  Lines: TStringList;
  I, Count: Integer;
  Line: String;
begin
  Result := '';
  Lines := TStringList.Create;
  try
    Lines.Text := Text;
    Count := 0;
    for I := 0 to Lines.Count - 1 do
      if Trim(Lines[I]) <> '' then begin
        Count := Count + 1;
        Line := Trim(Lines[I]);
      end;
  finally
    Lines.Free;
  end;
  if Count <> 1 then exit;
  I := Pos('","', Line);
  if (I = 0) or (Copy(Line, Length(Line), 1) <> '"') then exit;
  Result := AccountSid(Copy(Line, I + 3, Length(Line) - I - 3));
end;

function OwnSid(): String;
var
  Output: TExecOutput;
  Code, I: Integer;
  Text: String;
begin
  Result := '';
  if not ExecAndCaptureOutput(ExpandConstant('{sys}\whoami.exe'), '/user /fo csv /nh', '', SW_HIDE, ewWaitUntilTerminated, Code, Output) or (Code <> 0) then exit;
  for I := 0 to GetArrayLength(Output.StdOut) - 1 do Text := Text + Output.StdOut[I] + #13#10;
  Result := SidOf(Text);
end;

// One of that account's folders (AppData, Desktop): its User Shell Folders value, %USERPROFILE% from the machine's
// profile list; Usual (under the profile) when the value is missing or names another variable; '' with no profile.
function ShellFolderOf(const Sid, Name, Usual: String): String;
var
  Profile: String;
begin
  Result := '';
  if not RegQueryStringValue(HKLM64, 'SOFTWARE\Microsoft\Windows NT\CurrentVersion\ProfileList\' + Sid, 'ProfileImagePath', Profile) then exit;
  StringChangeEx(Profile, '%SystemDrive%', ExpandConstant('{sd}'), True);
  Profile := RemoveBackslash(Profile);
  if RegQueryStringValue(HKU, Sid + '\Software\Microsoft\Windows\CurrentVersion\Explorer\User Shell Folders', Name, Result) then
    StringChangeEx(Result, '%USERPROFILE%', Profile, True);
  if (Result = '') or (Pos('%', Result) > 0) then Result := Profile + '\' + Usual;
  Result := RemoveBackslash(Result);
end;

// True when another account started this Setup: StarterSid, StarterAppData and StarterSwap (the shared folder, removed
// at the end) are then set.
function Starter(): Boolean;
var
  Own, Sid, Guid, Swap, F: String;
  Raw: AnsiString;
  Code: Integer;
  Made: Boolean;
begin
  if not StarterKnown then begin
    StarterKnown := True;
    if IsAdminInstallMode then begin
      Own := OwnSid();
      Sid := '';
      Swap := '';
      Made := False;
      Guid := NewGuid();
      if Guid <> '' then begin
        Swap := ExpandConstant('{commonappdata}\{#Pas(FamilyName)}-setup-') + Guid;
        F := Swap + '\starter.txt';
        Made := CreateDir(Swap);  // never one that is there already
        try
          if Made and
             ExecAsOriginalUser(ExpandConstant('{cmd}'), '/s /c ""' + ExpandConstant('{sys}\whoami.exe') + '" /user /fo csv /nh > "' + F + '""', '',
                                SW_HIDE, ewWaitUntilTerminated, Code) and
             (Code = 0) and LoadStringFromFile(F, Raw) then Sid := SidOf(String(Raw));
        except
          Say('asking the account that started this Setup failed: ' + GetExceptionMessage);
        end;
      end;
      if (Own = '') or (Sid = '') then
        Say('the account that started this Setup: unknown (this one ' + Own + '); nothing else read')
      else if CompareText(Own, Sid) = 0 then
        Say('started by this account (' + Own + ')')
      else if not RegKeyExists(HKU, Sid) then
        Say('started by ' + Sid + ', whose registry is not loaded: nothing else read')
      else begin
        StarterAppData := ShellFolderOf(Sid, 'AppData', 'AppData\Roaming');
        if StarterAppData = '' then Say('started by ' + Sid + ', whose profile is not listed: nothing else read')
        else begin
          StarterSid := Sid;
          StarterSwap := Swap;
          Say('started by another account: ' + Sid + ' (its AppData ' + StarterAppData + '); this Setup runs as ' + Own);
        end;
      end;
      if Made and (StarterSwap = '') then DelTree(Swap, True, True, True);
    end;
  end;
  Result := StarterSid <> '';
end;

// The family record: that account's, when another one started this Setup.
function RootRecordPath(): String;
begin
  if Starter() then Result := StarterAppData + '\{#Pas(FamilyName)}\{#Pas(RootRecordName)}'
  else Result := ExpandConstant(RootRecord);
end;

;@ setup-starts
{ The recorded family folder, or '' (none, unreadable, or the other install mode's: an only-for-me install never
  defaults into an all-users folder it cannot write, nor an all-users one into a user's). }
function RecordedRoot(): String;
var
  Raw: AnsiString;
  Lines: TStringList;
  I: Integer;
  Root, Scope: String;
begin
  Result := '';
  if not LoadStringFromFile(RootRecordPath(), Raw) then exit;
  Lines := TStringList.Create;
  try
    Lines.Text := UTF8Decode(Raw);
    for I := 0 to Lines.Count - 1 do begin
      if Pos('root=', Lines[I]) = 1 then Root := Trim(Copy(Lines[I], 6, MaxInt));
      if Pos('scope=', Lines[I]) = 1 then Scope := Trim(Copy(Lines[I], 7, MaxInt));
    end;
  finally
    Lines.Free;
  end;
  if Root = '' then exit;
  if ((Scope = 'all') and not IsAdminInstallMode) or ((Scope = 'user') and IsAdminInstallMode) then begin
    Say('the recorded family folder ' + Root + ' is for ' + Scope + ' users: not this install mode''s');
    exit;
  end;
  Result := RemoveBackslash(Root);
end;

{ After an install: this folder is the family's, the default for every game and the launcher from now on. }
procedure WriteRoot();
var
  Lines: TArrayOfString;
  Path, Tmp, Scope: String;
  Code: Integer;
begin
  Path := RootRecordPath();
  Tmp := Path + '.tmp';
  if IsAdminInstallMode then Scope := 'all' else Scope := 'user';
  SetArrayLength(Lines, 4);
  Lines[0] := 'root=' + RemoveBackslash(ExpandConstant('{app}'));
  Lines[1] := 'scope=' + Scope;
  Lines[2] := 'by=launcher';
  Lines[3] := 'at=' + GetDateTimeString('yyyy/mm/dd', '-', ':');
  if Starter() then begin
    // Written by that account's own process, so the file is its own: copied from the shared folder.
    Tmp := StarterSwap + '\{#Pas(RootRecordName)}';
    if SaveStringsToUTF8FileWithoutBOM(Tmp, Lines, False) and
       ExecAsOriginalUser(ExpandConstant('{cmd}'), '/s /c "(if not exist "' + ExtractFileDir(Path) + '" mkdir "' + ExtractFileDir(Path) + '") & copy /y "' +
                          Tmp + '" "' + Path + '.tmp" >nul && move /y "' + Path + '.tmp" "' + Path + '" >nul"', '', SW_HIDE, ewWaitUntilTerminated, Code) and
       (Code = 0) and FileExists(Path) then
      Say('the family folder recorded by the account that started this Setup: ' + Lines[0] + ' (' + Scope + ') in ' + Path)
    else
      Say('the family folder could not be recorded in ' + Path + ' by the account that started this Setup');
    exit;
  end;
  ForceDirectories(ExtractFileDir(Path));
  if SaveStringsToUTF8FileWithoutBOM(Tmp, Lines, False) and (not FileExists(Path) or DeleteFile(Path)) and RenameFile(Tmp, Path) then
    Say('the family folder recorded: ' + Lines[0] + ' (' + Scope + ')')
  else
    Say('the family folder could not be recorded in ' + Path);
end;

{ The family's name in the install mode's Programs folder, or the recorded family folder. }
function DefaultDir(Param: String): String;
var
  Root: String;
begin
#ifdef FamilyRootStandIn
  if IsAdminInstallMode then Result := '{#FamilyRootStandIn}\commonpf\{#Pas(FamilyName)}'
  else Result := '{#FamilyRootStandIn}\userpf\{#Pas(FamilyName)}';
#else
  Result := ExpandConstant('{autopf}\{#Pas(FamilyName)}');
#endif
;@ default-folder
  Root := RecordedRoot();
  if Root <> '' then begin
    Result := Root;
    Say('the recorded family folder: ' + Root);
  end;
end;

;@ pages
#ifdef Twin
{ A twin never installs into or under a player's family folder (this account's Programs\<name> or Program
  Files\<name>), whatever its default or /DIR said: a real launcher may be there. }
function UnderDir(const Dir, Parent: String): Boolean;
begin
  Result := (CompareText(Dir, Parent) = 0) or (CompareText(Copy(Dir, 1, Length(Parent) + 1), Parent + '\') = 0);
end;

function TwinRefuses(): String;
var
  App: String;
begin
  Result := '';
  App := RemoveBackslash(ExpandConstant('{app}'));
  if UnderDir(App, ExpandConstant('{userpf}\{#Pas(FamilyName)}')) or UnderDir(App, ExpandConstant('{commonpf}\{#Pas(FamilyName)}')) then begin
    Result := 'a twin never installs into a player''s family folder: ' + App;
    Say(Result);
  end;
end;
#endif

{ A Setup a launcher started (its update, or at its exit) begins only once every launcher of this
  AppId has ended (each holds Local\<AppId>-running while it runs, sdl_update.cpp), so Restart Manager never finds one
  still closing (under /SUPPRESSMSGBOXES it would abort). Up to 60 s; then Restart Manager's own check, and the next
  start tries again. /DNoLauncherWait: the check's break. }
procedure WaitForLaunchers();
var
  I: Integer;
begin
#ifndef NoLauncherWait
  if not WizardSilent or not (RelaunchAsked or AfterExit or LauncherUpdate()) then Exit;
  for I := 1 to 600 do begin
    if not CheckForMutexes('Local\{#LauncherAppId}-running') then begin
      if I > 1 then Say('the launcher has ended (waited ' + IntToStr((I - 1) * 100) + ' ms)');
      Exit;
    end;
    Sleep(100);
  end;
  Say('a launcher still runs after 60 s: Restart Manager''s check goes on');
#endif
end;

#ifdef Small
{ The first of Chromium's files the launcher in this folder lacks or has otherwise ("<sha256>  <path>" lines); '' none.
  The launcher looked too (small_update.cpp); this is for what changed since, and for a Setup started by hand. }
function ChromiumLacks(): String;
var
  Lines: TArrayOfString;
  I: Integer;
  P: String;
begin
  Result := 'chromium-files.txt';
  ExtractTemporaryFile('chromium-files.txt');
  if not LoadStringsFromFile(ExpandConstant('{tmp}\chromium-files.txt'), Lines) or (GetArrayLength(Lines) = 0) then exit;
  for I := 0 to GetArrayLength(Lines) - 1 do begin
    Result := Copy(Lines[I], 67, Length(Lines[I]));
    P := ExpandConstant('{app}\') + Result;
    StringChangeEx(P, '/', '\', True);
    if not FileExists(P) then exit;
    try
      if CompareText(GetSHA256OfFile(P), Copy(Lines[I], 1, 64)) <> 0 then exit;
    except
      exit;
    end;
  end;
  Result := '';
end;
#endif

function PrepareToInstall(var NeedsRestart: Boolean): String;
#ifdef Small
var
  Code: Integer;
#endif
begin
  Result := '';
  WaitForLaunchers();
#ifdef Twin
  Result := TwinRefuses();
#endif
#ifdef Small
  if Result <> '' then exit;
  Result := ChromiumLacks();
  if Result = '' then exit;
  Say('refused, nothing changed: ' + Result + ' is not what this update goes with');
  { The launcher that started this has gone: open it again, as it was. It noted that this small one was
    started (launcher-update-small.txt), so it gets the whole one next. }
  if OpenAgain() and FileExists(ExpandConstant('{app}\{#Program}.exe')) then
    ExecAsOriginalUser(ExpandConstant('{app}\{#Program}.exe'), '{#ReopenHidden}', ExpandConstant('{app}'), SW_SHOWNORMAL, ewNoWait, Code);
  Result := 'This Setup only updates a launcher that is in this folder already, and the one there is missing or was changed. Nothing was changed. Get {#Stem}{#AppVersion}-windows-setup.exe instead: it installs all of it.';
#endif
end;

{ BT-207: a file a stopped Setup left half written: Inno's own name for one, is-<5 to 10 letters and digits>.tmp. }
function StoppedName(const Name: String): Boolean;
var
  I: Integer;
begin
  Result := False;
  if (Length(Name) < 12) or (Length(Name) > 17) or (Copy(Name, 1, 3) <> 'is-') or (Copy(Name, Length(Name) - 3, 4) <> '.tmp') then exit;
  for I := 4 to Length(Name) - 4 do
    if not (((Name[I] >= '0') and (Name[I] <= '9')) or ((Name[I] >= 'A') and (Name[I] <= 'Z'))) then exit;
  Result := True;
end;

procedure RemoveStoppedIn(const Dir: String; Deep: Boolean);
var
  F: TFindRec;
begin
  if not FindFirst(Dir + '\*', F) then exit;
  try
    repeat
      if F.Attributes and FILE_ATTRIBUTE_REPARSE_POINT <> 0 then continue;
      if F.Attributes and FILE_ATTRIBUTE_DIRECTORY <> 0 then begin
        if Deep and (F.Name <> '.') and (F.Name <> '..') then RemoveStoppedIn(Dir + '\' + F.Name, True);
      end else if StoppedName(F.Name) then begin
        if DeleteFile(Dir + '\' + F.Name) then Say('a stopped Setup''s file removed: ' + Dir + '\' + F.Name)
        else Say('a stopped Setup''s file could not be removed: ' + Dir + '\' + F.Name);
      end;
    until not FindNext(F);
  finally
    FindClose(F);
  end;
end;

{ The folder itself and the package's own subfolders, never a game's beside them. }
procedure RemoveStoppedFiles();
var
  App: String;
begin
  App := RemoveBackslash(ExpandConstant('{app}'));
  RemoveStoppedIn(App, False);
  RemoveStoppedIn(App + '\assets', True);
  RemoveStoppedIn(App + '\licenses', True);
  RemoveStoppedIn(App + '\{#Chromium}', True);
end;

{ A folder and all in it. A link in it goes as a link: what it leads to is somebody else's. }
procedure RemoveTree(const Dir: String);
var
  F: TFindRec;
  Names: TStringList;  { each with what it is before it: f(ile), l(ink to a folder), d(irectory) }
  Name, Kind: String;
  I: Integer;
begin
  Names := TStringList.Create;
  try
    if FindFirst(Dir + '\*', F) then
      try
        repeat
          if F.Attributes and FILE_ATTRIBUTE_DIRECTORY = 0 then Kind := 'f'
          else if F.Attributes and FILE_ATTRIBUTE_REPARSE_POINT <> 0 then Kind := 'l'
          else Kind := 'd';
          if (F.Name <> '.') and (F.Name <> '..') then Names.Add(Kind + F.Name);
        until not FindNext(F);
      finally
        FindClose(F);
      end;
    for I := 0 to Names.Count - 1 do begin
      Kind := Copy(Names[I], 1, 1);
      Name := Dir + '\' + Copy(Names[I], 2, Length(Names[I]) - 1);
      if Kind = 'f' then DeleteFile(Name)
      else if Kind = 'l' then RemoveDir(Name)
      else RemoveTree(Name);
    end;
  finally
    Names.Free;
  end;
  RemoveDir(Dir);
end;

{ chromium-<numbers and dots>: the only names a package gives the folder. }
function ChromiumName(const Name: String): Boolean;
var
  I: Integer;
begin
  Result := (Copy(Name, 1, 9) = 'chromium-') and (Length(Name) > 9);
  for I := 10 to Length(Name) do
    if not (((Name[I] >= '0') and (Name[I] <= '9')) or (Name[I] = '.')) then Result := False;
end;

{ window-<8 of 0-9a-f>: one for each data folder a launcher has had (page_launcher.cpp, window_data). }
function CacheName(const Name: String): Boolean;
var
  I: Integer;
begin
  Result := (Copy(Name, 1, 7) = 'window-') and (Length(Name) = 15);
  for I := 8 to Length(Name) do
    if not (((Name[I] >= '0') and (Name[I] <= '9')) or ((Name[I] >= 'a') and (Name[I] <= 'f'))) then Result := False;
end;

{ The folders of those names in Dir, but Keep; never through a link. }
procedure RemoveOurs(const Dir: String; Caches: Boolean; const Keep: String);
var
  F: TFindRec;
  Names: TStringList;
  I: Integer;
begin
  Names := TStringList.Create;
  try
    if FindFirst(Dir + '\*', F) then
      try
        repeat
          if F.Attributes and FILE_ATTRIBUTE_DIRECTORY = 0 then continue;
          if (Caches and not CacheName(F.Name)) or (not Caches and not ChromiumName(F.Name)) or (CompareText(F.Name, Keep) = 0) then continue;
          if F.Attributes and FILE_ATTRIBUTE_REPARSE_POINT <> 0 then Say('a link, left as it is: ' + Dir + '\' + F.Name)
          else Names.Add(F.Name);
        until not FindNext(F);
      finally
        FindClose(F);
      end;
    for I := 0 to Names.Count - 1 do begin
      RemoveTree(Dir + '\' + Names[I]);
      if DirExists(Dir + '\' + Names[I]) then Say('not all of it could be removed: ' + Dir + '\' + Names[I])
      else Say('removed: ' + Dir + '\' + Names[I]);
    end;
  finally
    Names.Free;
  end;
end;

{ What Chromium kept for itself, this account's: nothing of the player's is in it. }
procedure RemoveCaches();
var
  Dir: String;
  F: TFindRec;
begin
  Dir := ExpandConstant('{localappdata}\{#Program}');
  if not FindFirst(Dir, F) then exit;
  FindClose(F);
  if F.Attributes and FILE_ATTRIBUTE_REPARSE_POINT <> 0 then exit;
  RemoveOurs(Dir, True, '');
  RemoveDir(Dir);  // only when nothing else is in it
end;

{ BT-207: what earlier versions had and this one doesn't, removed once this one is all in ([InstallDelete] ran first,
  so a stopped Setup left the old launcher without them). No name in the family's part may be a file this package ships. }
procedure RemoveEarlierFiles();
var
  App: String;
begin
  App := ExpandConstant('{app}\');
;@ earlier-files
  { Another version's Chromium: this one's is in, and the launcher that uses it. }
  RemoveOurs(ExpandConstant('{app}'), False, '{#Chromium}');
end;

{ A real copy failure, as a full disk or a file in use would give: a folder where the file goes. Inno's own error
  then (Abort under /SUPPRESSMSGBOXES) rolls the install back; an exception here would only be logged. }
procedure FailForTest();
begin
  Say('FailForTest: a folder put where fail-for-test.txt goes, so its copy fails');
  ForceDirectories(ExpandConstant('{app}\fail-for-test.txt\in-the-way'));
end;

{ A shortcut pointed elsewhere only when it goes exactly to From. }
procedure Repoint(const Lnk, From, To_: String);
var
  Shell, S: Variant;
begin
  if not FileExists(Lnk) then exit;
  try
    Shell := CreateOleObject('WScript.Shell');
    S := Shell.CreateShortcut(Lnk);
    if CompareText(S.TargetPath, From) <> 0 then exit;  { not ours: left alone, unlogged }
    S.TargetPath := To_;
    S.WorkingDirectory := ExtractFileDir(To_);
    S.Save;
    Say('shortcut ' + Lnk + ' now goes to ' + To_);
  except
    Say('shortcut ' + Lnk + ' could not be changed: ' + GetExceptionMessage);
  end;
end;

{ The player's taskbar pins to From, pointed at To_. }
procedure RepointPins(const From, To_: String);
var
  Dir: String;
  F: TFindRec;
begin
  Dir := ExpandConstant('{userappdata}\Microsoft\Internet Explorer\Quick Launch\User Pinned\TaskBar');
  if FindFirst(Dir + '\*.lnk', F) then begin
    try
      repeat
        Repoint(Dir + '\' + F.Name, From, To_);
      until not FindNext(F);
    finally
      FindClose(F);
    end;
  end;
end;

{ A launcher registration taken over: in place (its registration and uninstaller only; the files are this install's
  now), or moved (its own uninstaller run once this install is in, then this install's shortcuts made again: that
  uninstaller removes the shortcuts of the same names). What names it in the log and on the last page. }
procedure TakeOver(Root: Integer; const Key, Dir, Uninstaller, What: String; AsStarter: Boolean);
var
  App, Exe, Old: String;
  Code, I: Integer;
  Elevate: Boolean;
begin
  App := RemoveBackslash(ExpandConstant('{app}'));
  Exe := App + '\{#Program}.exe';
  Old := Dir + '\{#Program}.exe';
  Elevate := not (IsAdminInstallMode or (Root = HKCU));
  if Elevate and (CompareText(Dir, App) = 0) then begin
    Note('The ' + What + ' installed for all users is still registered for ' + Dir + '. Remove it in Settings > Apps (it needs administrator rights).');
    exit;
  end;
  if CompareText(Dir, App) = 0 then begin
    { Its uninstaller's files, unless they are this install's own (the same AppId keeps unins000; another gets unins001). }
    if (Uninstaller <> '') and (CompareText(ExtractFileDir(Uninstaller), Dir) = 0) and
       (CompareText(Uninstaller, ExpandConstant('{uninstallexe}')) <> 0) then begin
      DeleteFile(Uninstaller);
      DeleteFile(ChangeFileExt(Uninstaller, '.dat'));
      DeleteFile(ChangeFileExt(Uninstaller, '.msg'));
    end;
    if RegDeleteKeyIncludingSubkeys(Root, Key) then Say('the ' + What + '''s registration removed (the same folder)')
    else Say('the ' + What + '''s registration could not be removed');
    exit;
  end;
  if (Uninstaller = '') or not FileExists(Uninstaller) then begin
    Note('The ' + What + ' in ' + Dir + ' has no uninstaller; it was left there.');
    exit;
  end;
  if Elevate then begin
    { An all-users copy from an "only for me" install: its uninstaller asks Windows for
      administrator rights, one prompt, said on the page first; declined, the note says how to remove it. }
    WizardForm.StatusLabel.Caption := 'Removing the ' + What + ' installed for all users: Windows asks for permission.';
    Say('asking Windows for rights to run the ' + What + '''s uninstaller (all users): ' + Uninstaller);
    if not ShellExec('runas', Uninstaller, '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART', '', SW_HIDE, ewWaitUntilTerminated, Code) then begin
      Note('The ' + What + ' installed for all users is still in ' + Dir + ' (' + SysErrorMessage(Code) + '). Remove it in Settings > Apps.');
      exit;
    end;
  end else if AsStarter then begin
    // Its own uninstaller as its own account: it removes that account's shortcuts and registration.
    Say('running the ' + What + '''s uninstaller as the account that started this Setup: ' + Uninstaller);
    if not ExecAsOriginalUser(Uninstaller, '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART', '', SW_HIDE, ewWaitUntilTerminated, Code) then begin
      Note('The ' + What + ' in ' + Dir + ' could not be removed (' + SysErrorMessage(Code) + '); remove it in Settings > Apps.');
      exit;
    end;
  end else begin
    Say('running the ' + What + '''s uninstaller: ' + Uninstaller);
    if not Exec(Uninstaller, '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART', '', SW_HIDE, ewWaitUntilTerminated, Code) then begin
      Note('The ' + What + ' in ' + Dir + ' could not be removed (' + SysErrorMessage(Code) + '); remove it in Settings > Apps.');
      exit;
    end;
  end;
  { Inno's uninstaller goes on from a copy of itself in %TEMP%: waited for until its registration is gone. }
  I := 0;
  while RegKeyExists(Root, Key) and (I < OldWait) do begin
    Sleep(500);
    I := I + 1;
  end;
  if RegKeyExists(Root, Key) then Note('The ' + What + '''s uninstaller did not finish; ' + Dir + ' may still hold it.')
  else Say('the ' + What + ' removed from ' + Dir);
  if DirExists(Dir) then Say(Dir + ' still holds files that were not the launcher''s: left there');
  { This install's shortcuts, made again where that uninstaller took the same names away. }
  if not FileExists(ExpandConstant('{autoprograms}\{#Pas(Shortcut)}.lnk')) then
    CreateShellLink(ExpandConstant('{autoprograms}\{#Pas(Shortcut)}.lnk'), '{#Pas(ShortcutComment)}', Exe, '', App, '', 0, SW_SHOWNORMAL);
  if WizardIsTaskSelected('desktopicon') and not FileExists(ExpandConstant('{autodesktop}\{#Pas(Shortcut)}.lnk')) then
    CreateShellLink(ExpandConstant('{autodesktop}\{#Pas(Shortcut)}.lnk'), '{#Pas(ShortcutComment)}', Exe, '', App, '', 0, SW_SHOWNORMAL);
  // Pins are in the player's profile: this account's here; that account's are the launcher's to repoint at its start.
  if AsStarter then Say('that account''s taskbar pins to ' + Old + ' left as they are')
  else RepointPins(Old, Exe);
end;

{ This launcher installed in the other mode: an all-users install takes over this user's own copy, one launcher
  left. An only-for-me install leaves an all-users copy where it is (it is every user's, so one user's
  install doesn't remove it), logged, with no permission asked. }
procedure TakeOverOtherMode();
var
  Root: Integer;
  Key, Dir, Uninstaller: String;
begin
  // Over the shoulder: the player's own copy (their HKU), as HKCU's would be had they an administrator's rights.
  if IsAdminInstallMode and Starter() then begin
    Key := StarterSid + '\' + OwnKey;
    if RegQueryStringValue(HKU, Key, 'Inno Setup: App Path', Dir) then begin
      if not RegQueryStringValue(HKU, Key, 'UninstallString', Uninstaller) then Uninstaller := '';
      Say('this launcher is also installed only for the account that started this Setup (HKU\' + StarterSid + '): ' + RemoveBackslash(Dir));
      TakeOver(HKU, Key, RemoveBackslash(Dir), RemoveQuotes(Uninstaller), '{#Pas(LauncherName)} (that account''s own)', True);
    end;
  end;
  if IsAdminInstallMode then Root := HKCU else Root := HKLM64;
  if not RegQueryStringValue(Root, OwnKey, 'Inno Setup: App Path', Dir) then begin
    if IsAdminInstallMode or not RegQueryStringValue(HKLM32, OwnKey, 'Inno Setup: App Path', Dir) then exit;
    Root := HKLM32;
  end;
  Dir := RemoveBackslash(Dir);
  if not IsAdminInstallMode then begin
    Say('this launcher is also installed for all users (' + HiveName(Root) + '): ' + Dir + ': kept, an install only for me leaves it');
    exit;
  end;
  if not RegQueryStringValue(Root, OwnKey, 'UninstallString', Uninstaller) then Uninstaller := '';
  Uninstaller := RemoveQuotes(Uninstaller);
  Say('this launcher is also installed in the other mode (' + HiveName(Root) + '): ' + Dir);
  TakeOver(Root, OwnKey, Dir, Uninstaller, '{#Pas(LauncherName)} (' + HiveName(Root) + ')', False);
end;

;@ after-code
procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssInstall then RemoveStoppedFiles();
  if CurStep <> ssPostInstall then exit;
  { Nothing taken over unless this install is really in place. }
  if not FileExists(ExpandConstant('{app}\{#Program}.exe')) then begin
    Say('this install has no {#Program}.exe in ' + ExpandConstant('{app}') + ': nothing earlier taken over');
    exit;
  end;
  RemoveEarlierFiles();
  WriteRoot();
  TakeOverOtherMode();
;@ installed
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then RemoveStoppedFiles();
  if CurUninstallStep <> usPostUninstall then exit;
  RemoveOurs(ExpandConstant('{app}'), False, '');
  RemoveCaches();
  RemoveDir(ExpandConstant('{app}'));  // [UninstallDelete]'s turn is over: only when it is empty now
end;

procedure DeinitializeSetup();
begin
  if StarterSwap <> '' then DelTree(StarterSwap, True, True, True);
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if (CurPageID = wpFinished) and (Notes <> '') then
    WizardForm.FinishedLabel.Caption := WizardForm.FinishedLabel.Caption + #13#10#13#10 + Notes;
  // A launcher's update: a page shown anyway (one ShouldSkipPage is not asked about) and the last one go on by
  // themselves, the last with its Launch box ticked, so the launcher opens again.
  if LauncherUpdate() and not WizardSilent and (CurPageID <> wpInstalling) then begin
    Say('a launcher''s update: page ' + IntToStr(CurPageID) + ' goes on by itself');
    // Posted, not called: a click made inside a page change (the next page's, nested in this one's) is ignored.
    PostMessage(WizardForm.NextButton.Handle, $00F5, 0, 0);  // BM_CLICK
  end;
end;
