# A game's Windows Setup stopped part way, as a shutdown stops it, headless, for any game of the family (BT-217). A Setup
# must write the game's program last and remove what earlier versions had only after it, so a stop leaves the old game,
# which updates again, or the new one whole. One script for all; what differs is each game's setup_cases\<key>.psd1.
#
#   stopped_setup_cases.ps1 -Work <empty folder under E:\claude-files\scratch> -Game <its .psd1> -Repo <its checkout>
#                           -IssBefore <its installer.iss before the fix> -Old <a released package's folder>
#                           -New <a later package's folder> [-Iscc <iscc.exe>] [-Look] [-Only stops,first,failed,shared,break]
# The first case also uninstalls: a player's files in the package's folders stay (BT-219), and in a game with Links in
# its .psd1 a folder the player made a link (BT-241).
# -Look: one install and one start only, then what they touched (run it first on a new game). -Only: some of the cases.
#
# Every Setup is a twin (twin_safe.ps1): a stand-in AppId, its shortcuts and user folders under -Work, always /DIR under
# -Work, never the folder it would pick itself. The programs start with stand-in user folders and no report address, and
# only with the game's quiet option. The computer's real places are compared before and after: a change fails
# the run.
# The new package is -New with every file changed by a byte and three added, so a file left old or missing shows.
# Run it in an administrator shell (the all-users cases).
param(
  [Parameter(Mandatory = $true)][string]$Work,
  [Parameter(Mandatory = $true)][string]$Game,
  [Parameter(Mandatory = $true)][string]$Repo,
  [Parameter(Mandatory = $true)][string]$IssBefore,
  [Parameter(Mandatory = $true)][string]$Old,
  [Parameter(Mandatory = $true)][string]$New,
  [string]$Iscc = "$env:LOCALAPPDATA\Programs\Inno Setup 7\ISCC.exe",
  [switch]$Look,
  [string[]]$Only = @('stops', 'first', 'failed', 'shared', 'break')
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'twin_safe.ps1')
$clock = [Diagnostics.Stopwatch]::StartNew()
$Utf8 = New-Object Text.UTF8Encoding $false
$G = Import-PowerShellDataFile -LiteralPath $Game
foreach ($k in 'Key', 'Exe', 'AppId', 'Iss', 'Define', 'User') { if (-not $G[$k]) { throw "$Game has no $k" } }
if (-not $Work.StartsWith('E:\claude-files\scratch\', 'OrdinalIgnoreCase')) { throw 'Work goes under E:\claude-files\scratch' }
if ((Test-Path $Work) -and @(Get-ChildItem -Force $Work).Count) { throw "$Work is not empty" }
New-Item -ItemType Directory -Force $Work | Out-Null
function Log([string]$s) { Write-Host $s; Add-Content -LiteralPath (Join-Path $Work 'cases.log') -Value $s -Encoding UTF8 }

# The stand-in AppIds of these cases, one a game.
$n = [array]::IndexOf(@('mw3', 'pm', 'mw1', 'mw1r', 'chi', 'chr', 'mcg'), $G.Key) + 1
if (-not $n) { throw "no stand-in AppId for $($G.Key): add its key to the list" }
$Stand = 'B7E5F217-1A2B-4C3D-8E4F-5A6B7C8D9E{0:X2}' -f $n
$Uninstall = 'SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall'
$Keys = @("HKCU:\$Uninstall\{$Stand}_is1", "HKLM:\$Uninstall\{$Stand}_is1", "HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\{$Stand}_is1")
# The other games whose files this one's Setup may meet in its folder (the shared cases), registered by these cases only.
$Others = @($G.Others | Where-Object { $_ }); $i = 0x10
foreach ($o in $Others) { $i++; $o.Stand = 'B7E5F217-1A2B-4C3D-8E4F-5A6B7C8D9E{0:X2}' -f $i }
$OtherKeys = @($Others | ForEach-Object { "HKCU:\$Uninstall\{$($_.Stand)}_is1"; "HKLM:\$Uninstall\{$($_.Stand)}_is1" })
foreach ($k in $Keys + $OtherKeys) { if (Test-Path $k) { throw "a stand-in registration is left from an earlier run: $k" } }

# --- What the Setups and programs started here inherit ---------------------------------------------------------
$Twin = Join-Path $Work 'twin'
$envs = @{ TEMP = "$Work\temp"; TMP = "$Work\temp"; SDL_VIDEO_DRIVER = 'dummy'; SDL_AUDIO_DRIVER = 'dummy'
           MW3_COUNTS_TO = 'http://127.0.0.1:9'; MW3_REPORT_TO = 'http://127.0.0.1:9' }
New-Item -ItemType Directory -Force "$Work\temp", "$Work\env\Roaming", "$Work\env\Local" | Out-Null
$RealAppData, $RealLocal, $RealTemp = $env:APPDATA, $env:LOCALAPPDATA, $env:TEMP
foreach ($k in $envs.Keys) { Set-Item "env:$k" $envs[$k] }

# --- The real places --------------------------------------------------------------------------------------------
# Other checks' stand-ins (all B7E5F...) may come and go beside this run; this one's own are checked by Leftovers.
$also = @("$RealLocal\Programs\BattleTech", "$RealLocal\BattleTech", "$env:ProgramFiles\BattleTech", "${env:ProgramFiles(x86)}\BattleTech")
$real = Watch-Lines @('B7E5F') $also @('BattleTech')
Log "real places: $($real.Count) lines"
$results = @()
function Row([string]$case, [string]$name, [bool]$ok, [string]$more = '') {
  $script:results += [pscustomobject]@{ Case = $case; Name = $name; Ok = $ok }
  if (-not $ok) { Log "    FAIL  $name$(if ($more) { ": $more" })" }
}
function Check-Real([string]$case) {
  $d = @(Watch-Diff $script:real (Watch-Lines @('B7E5F') $also @('BattleTech')))
  Row $case 'no real place changed' (-not $d.Count) ($d -join '; ')
}

# --- The packages ------------------------------------------------------------------------------------------------
function Tree-Of([string]$dir) {
  $root = (Get-Item -LiteralPath $dir).FullName.TrimEnd('\'); $files = @{}
  foreach ($f in Get-ChildItem -LiteralPath $root -Recurse -Force -File) {
    $rel = $f.FullName.Substring($root.Length + 1)
    if ($rel -notmatch '^(unins\d+\..*|portable\.txt|rebuild-game-folder\.txt)$') { $files[$rel] = (Get-FileHash -LiteralPath $f.FullName).Hash }
  }
  return $files
}
function Tree-Diff([hashtable]$want, [hashtable]$have) { return @($want.Keys | Where-Object { $have[$_] -ne $want[$_] }) }
function Put([string]$path, [string]$text) {
  New-Item -ItemType Directory -Force (Split-Path -Parent $path) | Out-Null
  [IO.File]::WriteAllText($path, $text, $Utf8)
}
$DistNew = Join-Path $Work 'dist-new'
Copy-Item -Recurse -LiteralPath $New $DistNew
foreach ($f in Get-ChildItem -LiteralPath $DistNew -Recurse -File) {
  $s = [IO.File]::Open($f.FullName, 'Append'); $s.WriteByte(10); $s.Close()  # a line end: a program, a library and a JSON take it
}
$added = @("$(@($G.Own)[0])\new\page.txt", 'licenses\new\LICENSE', 'zz-new.txt')
foreach ($f in $added) { Put (Join-Path $DistNew $f) "new $f" }
$treeOld = Tree-Of $Old; $treeNew = Tree-Of $DistNew
$same = @($treeNew.Keys | Where-Object { $treeOld[$_] -eq $treeNew[$_] })
if ($same.Count) { throw "the new package has files like the old one's: $($same -join ', ')" }

# --- The Setups --------------------------------------------------------------------------------------------------
$issRel = $G.Iss.Replace('/', '\'); $issDir = Split-Path -Parent $issRel
$tree = Join-Path $Work 'iss'  # what an installer.iss reads beside it (its icon, known-files.txt, ..\package)
$top = $issDir.Substring(0, $issDir.LastIndexOf('\'))
New-Item -ItemType Directory -Force (Join-Path $tree (Split-Path -Parent $top)) | Out-Null
Copy-Item -Recurse (Join-Path $Repo $top) (Join-Path $tree $top)
function Twin-Text([string]$file) {
  $t = Twin-Iss ([IO.File]::ReadAllText($file)) $Twin
  if (-not $t.Contains('Compression=lzma2/max')) { throw "$file has no Compression line to turn off" }
  return $t.Replace('Compression=lzma2/max', 'Compression=none').Replace('SolidCompression=yes', 'SolidCompression=no')
}
# Stops dead after the file /STOPAFTER names, logging each file as it is in.
function Stop-Text([string]$text) {
  $out = [regex]::Replace($text, '(?m)^(Source: .*DestDir: "\{app\}".*?)(\r?)$', '$1; AfterInstall: FileDone$2')
  if ($out -eq $text) { throw 'Stop-Text: no [Files] line' }
  $code = @'
function TheProcess: THandle; external 'GetCurrentProcess@kernel32.dll stdcall';
function EndProcess(H: THandle; Code: Cardinal): Boolean; external 'TerminateProcess@kernel32.dll stdcall';
procedure FileDone();
var
  Name: String;
begin
  Name := ExpandConstant(CurrentFilename);
  Name := Copy(Name, Length(ExpandConstant('{app}')) + 2, Length(Name));
  Log('file done: ' + Name);
  if CompareText(Name, ExpandConstant('{param:STOPAFTER|}')) = 0 then EndProcess(TheProcess(), 7);
end;

'@
  $at = [regex]::Match($out, '(?im)^\[Code\][ \t]*\r?\n')
  if (-not $at.Success) { throw 'Stop-Text: no [Code]' }
  return $out.Insert($at.Index + $at.Length, $code)
}
# Fails just before the program (a folder can't be made inside a file), so Inno takes everything back.
function Fail-Text([string]$text) {
  $at = [regex]::Matches($text, '(?m)^Source: .*DestDir: "\{app\}".*$')
  return $text.Insert($at[$at.Count - 1].Index, "Source: `"{#Dist}\README.txt`"; DestDir: `"{app}\README.txt\x`"; Flags: ignoreversion`r`n")
}
New-Item -ItemType Directory -Force "$Work\setups" | Out-Null  # the compiles run together: two making it gave I/O error 183
$building = @()
function Build([string]$name, [string]$text, [string]$dist, [string]$version) {
  $iss = Join-Path (Join-Path $tree $issDir) "$name.iss"; $out = Join-Path $Work "setups\$name"
  [IO.File]::WriteAllText($iss, $text, (New-Object Text.UTF8Encoding $true))
  $a = @('/Qp', "/O$out", "/DDist=$dist", "/DAppVersion=$version", "/D$($G.Define)=$Stand") + @($G.Defines | Where-Object { $_ }) +
       @($Others | ForEach-Object { "/D$($_.Define)=$($_.Stand)" }) + @($iss)
  $p = Start-Process -FilePath $Iscc -ArgumentList (($a | ForEach-Object { "`"$_`"" }) -join ' ') -PassThru -WindowStyle Hidden -RedirectStandardOutput "$Work\iscc-$name.txt" -RedirectStandardError "$Work\iscc-$name-err.txt"
  $null = $p.Handle
  $script:building += [pscustomobject]@{ Name = $name; Process = $p }
}
function Built() {
  foreach ($b in $building) {
    $b.Process.WaitForExit()
    if ($b.Process.ExitCode) { Get-Content "$Work\iscc-$($b.Name).txt", "$Work\iscc-$($b.Name)-err.txt" | ForEach-Object { Log "  iscc: $_" }; throw "iscc $($b.Name) failed" }
    Set-Variable -Scope Script -Name "Setup_$($b.Name)" -Value @(Get-ChildItem -LiteralPath "$Work\setups\$($b.Name)" -Filter *.exe)[0].FullName
  }
}
$textNew = Twin-Text (Join-Path $Repo $issRel); $textBefore = Twin-Text $IssBefore
# The shared cases' files count as ones our earlier Setups shipped by a line each in the twin's known-files table.
if ($Others.Count) {
  $table = Join-Path $tree $G.Known.Replace('/', '\')
  foreach ($f in $Others.Files) { Put (Join-Path $Work 'known.txt') "known $f"
    Add-Content -LiteralPath $table -Value "$((Get-FileHash -LiteralPath (Join-Path $Work 'known.txt')).Hash.ToLower())  $($f.Replace('\', '/'))" -Encoding ASCII }
}
Build 'prev' $textBefore $Old '0.1.0'
if (-not $Look) {
  Build 'whole' $textNew $DistNew '99.0.0'
  Build 'stop' (Stop-Text $textNew) $DistNew '99.0.0'
  if ($Only -contains 'failed') { Build 'fail' (Fail-Text $textNew) $DistNew '99.0.0' }
  if ($Only -contains 'break') { Build 'stopbefore' (Stop-Text $textBefore) $DistNew '99.0.0' }
  Build 'wholebefore' $textBefore $DistNew '99.0.0'
}
Built
$Prev, $Whole, $Stop, $Fail, $StopBefore, $WholeBefore = $Setup_prev, $Setup_whole, $Setup_stop, $Setup_fail, $Setup_stopbefore, $Setup_wholebefore
Log ("built in {0:N0} s; stand-in AppId $Stand, {1} old files, {2} new" -f $clock.Elapsed.TotalSeconds, $treeOld.Count, $treeNew.Count)

# --- Running ------------------------------------------------------------------------------------------------------
$runs = 0
function Run-Setup([string]$exe, [string]$mode, [string]$dir, [string]$after = '', [string]$more = '') {
  if (-not $dir.StartsWith("$Work\", 'OrdinalIgnoreCase')) { throw "never outside Work: $dir" }
  $script:runs++
  $log = Join-Path $Work ('logs\{0:D2}-{1}.log' -f $script:runs, (Split-Path -Leaf (Split-Path -Parent $exe)))
  New-Item -ItemType Directory -Force (Split-Path $log) | Out-Null
  $line = "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /$mode /DIR=`"$dir`" /LOG=`"$log`""
  if ($after) { $line += " `"/STOPAFTER=$after`"" }
  if ($more) { $line += " $more" }
  $p = Start-Process -FilePath $exe -ArgumentList $line -Wait -PassThru -WindowStyle Hidden
  return [pscustomobject]@{ Code = $p.ExitCode; Log = $(if (Test-Path -LiteralPath $log) { [IO.File]::ReadAllText($log) } else { '' }) }
}
# The program with its quiet option: its words, and whether it ended by itself without an error.
function Start-Game([string]$dir) {
  $out = Join-Path $Work 'said.txt'; $err = Join-Path $Work 'said-err.txt'
  $env:APPDATA = "$Work\env\Roaming"; $env:LOCALAPPDATA = "$Work\env\Local"
  try {
    $p = Start-Process -FilePath (Join-Path $dir $G.Exe) -ArgumentList $G.Quiet -WorkingDirectory $dir -PassThru -WindowStyle Hidden -RedirectStandardOutput $out -RedirectStandardError $err
    $null = $p.Handle
    $ended = $p.WaitForExit(30000)
    if (-not $ended) { Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue }
  } finally { $env:APPDATA = $RealAppData; $env:LOCALAPPDATA = $RealLocal }
  $said = ([IO.File]::ReadAllText($out) + [IO.File]::ReadAllText($err)).Trim()
  return [pscustomobject]@{ Ok = $ended -and $p.ExitCode -eq 0; Said = $said; Code = $(if ($ended) { $p.ExitCode } else { 'stopped after 30 s' }) }
}
# The uninstall as Windows' Apps list starts it, silent; its exit code.
function Run-Uninstall([string]$key = $Keys[0]) {
  $un = (Get-ItemProperty $key).UninstallString.Trim('"')
  if (-not $un.StartsWith("$Work\", 'OrdinalIgnoreCase')) { throw "an uninstaller outside Work: $un" }
  $p = Start-Process -FilePath $un -ArgumentList '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART' -Wait -PassThru -WindowStyle Hidden
  for ($i = 0; $i -lt 120 -and ((Test-Path $key) -or (Test-Path -LiteralPath $un)); $i++) { Start-Sleep -Milliseconds 250 }
  return $p.ExitCode
}
# Uninstalled: only $keep is left, no empty folder, and the mark while anything is.
function Uninstall([string]$case, [string]$dir, [string[]]$keep) {
  $code = Run-Uninstall
  Row $case 'the uninstall ends without an error' ($code -eq 0 -and -not (Test-Path $Keys[0])) $code
  $rest = @(Get-ChildItem -LiteralPath $dir -Recurse -Force -File -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName.Substring($dir.Length + 1) } | Sort-Object)
  $want = @($keep) + @($(if ($keep.Count) { $mark }))
  Row $case "only the player's files are left, and the mark with them" (-not (Compare-Object @($rest + '') @($want + ''))) ($rest -join ', ')
  if (-not $keep.Count) { Row $case 'the folder is gone' (-not (Test-Path -LiteralPath $dir)) }
  $empty = @(Get-ChildItem -LiteralPath $dir -Recurse -Force -Directory -ErrorAction SilentlyContinue | Where-Object { -not @(Get-ChildItem -LiteralPath $_.FullName -Force).Count } | ForEach-Object { $_.FullName.Substring($dir.Length + 1) })
  Row $case 'no empty folder left' (-not $empty.Count) ($empty -join ', ')
  $links = @(Get-ChildItem -LiteralPath "$Twin\desktop", "$Twin\programs" -Force | ForEach-Object { $_.Name })
  Row $case 'no shortcut left' (-not $links.Count) ($links -join ', ')
}
# Between cases: this run's registration and folder, and the twin's user folders.
function Clean([string]$dir) {
  foreach ($k in $Keys + $OtherKeys) { if (Test-Path $k) { Remove-Item $k -Recurse -Force } }
  if ($dir -and $dir.StartsWith("$Work\", 'OrdinalIgnoreCase') -and (Test-Path -LiteralPath $dir)) { Remove-Item -LiteralPath $dir -Recurse -Force }
}

$User = Join-Path $Twin "appdata\$($G.User)"
$own = @($G.Own)                                              # the package's own folders
$stay = @("$($own[0])\my file.txt", 'install\ORIGINAL.DAT', 'install\is-0A1B2C3D4E.tmp', 'my mod\is-0A1B2C3D4E.tmp', 'is-mine.tmp') + @($G.Stay | Where-Object { $_ })
$half = @('is-0A1B2C3D4E.tmp') + @($own + 'licenses' | Select-Object -Unique | ForEach-Object { "$_\is-ZZZZZZZZZZ.tmp" })
$dropped = @($G.Dropped | Where-Object { $_ })                # what earlier versions had, removed by name
$mark = 'rebuild-game-folder.txt'
function Plant([string]$dir) {
  foreach ($f in $stay + $half + $dropped) { Put (Join-Path $dir $f) "planted $f" }
  foreach ($f in 'settings.txt', 'saves\one.sav') { Put (Join-Path $User $f) "planted $f" }
}
function Lost([string]$dir) {  # the player's files gone or changed
  $bad = @($stay | Where-Object { $p = Join-Path $dir $_; -not (Test-Path -LiteralPath $p) -or [IO.File]::ReadAllText($p) -ne "planted $_" })
  $bad += @('settings.txt', 'saves\one.sav' | Where-Object { $p = Join-Path $User $_; -not (Test-Path -LiteralPath $p) -or [IO.File]::ReadAllText($p) -ne "planted $_" })
  return $bad
}
function There([string]$dir, [string[]]$names) { return @($names | Where-Object { Test-Path -LiteralPath (Join-Path $dir $_) }) }
function Whole([string]$case, [string]$dir) {
  $bad = @(Tree-Diff $treeNew (Tree-Of $dir))
  Row $case 'the new version all in' (-not $bad.Count) ($bad -join ', ')
  $bad = @(There $dir ($half + $dropped))
  Row $case "a stopped Setup's files and what was dropped: gone" (-not $bad.Count) ($bad -join ', ')
  $bad = @(Lost $dir)
  Row $case "the player's files as they were" (-not $bad.Count) ($bad -join ', ')
  $s = Start-Game $dir
  Row $case 'the new game starts' $s.Ok "$($s.Code) $($s.Said)"
  return $s.Said
}

try {
  if ($Look) {
    $dir = Join-Path $Work 'g\look'
    $r = Run-Setup $Prev 'CURRENTUSER' $dir
    Row 'look' 'the Setup ended well' ($r.Code -eq 0) $r.Code
    Plant $dir
    $s = Start-Game $dir
    Row 'look' 'the game starts' $s.Ok "$($s.Code) $($s.Said)"
    Log "  it says: $($s.Said)"
    Log '  folders the Setup named in its log:'
    [regex]::Matches($r.Log, '[A-Za-z]:\\[^"\r\n]+') | ForEach-Object { $_.Value } | Where-Object { -not $_.StartsWith($Work, 'OrdinalIgnoreCase') } | Sort-Object -Unique | ForEach-Object { Log "    $_" }
    Log '  written under the stand-in user folders:'
    Get-ChildItem -LiteralPath $Twin, "$Work\env" -Recurse -Force -File | ForEach-Object { Log "    $($_.FullName.Substring($Work.Length))" }
    return
  }

  # The order the files go in, and a whole update.
  $order = @($treeNew.Keys | Where-Object { $_ -ne $G.Exe } | Sort-Object) + $G.Exe  # until a Setup says it
  if ($Only | Where-Object { $_ -ne 'first' }) {
  $dir = Join-Path $Work 'g\order'
  Run-Setup $Prev 'CURRENTUSER' $dir | Out-Null; Plant $dir
  $oldSays = (Start-Game $dir).Said
  $r = Run-Setup $Stop 'CURRENTUSER' $dir
  $order = @([regex]::Matches($r.Log, 'file done: ([^\r\n]+)') | ForEach-Object { $_.Groups[1].Value })
  $newSays = Whole 'whole update' $dir
  Row 'whole update' 'the program is the last file' ($order[-1] -eq $G.Exe) $order[-1]
  if ($G.Quiet -eq '--version') { Row 'whole update' 'the two versions say different names' ($oldSays -ne $newSays) $oldSays }
  Log "  $($order.Count) files, the last $($order[-1]); $($G.Exe) $($G.Quiet) says '$(@($oldSays -split "`n")[0].Trim())', the new one '$(@($newSays -split "`n")[0].Trim())'"
  Clean $dir
  }

  # The stops.
  $at = [ordered]@{ 'first' = $order[0]; 'middle' = $order[[int]($order.Count / 2)]; 'last but one' = $order[-2]; 'last' = $order[-1] }
  foreach ($mode in $(if ($Only -contains 'stops') { 'CURRENTUSER'; if ($G.AllUsers) { 'ALLUSERS' } })) {
    foreach ($a in $(if ($mode -eq 'CURRENTUSER') { @($at.Keys) } else { 'middle', 'last but one' })) {
      $case = "$mode, stopped after the $a file"; $dir = Join-Path $Work "g\$($mode.Substring(0, 3))-$($a.Replace(' ', ''))"
      Run-Setup $Prev $mode $dir | Out-Null; Plant $dir
      $r = Run-Setup $Stop $mode $dir $at[$a]
      $now = Tree-Of $dir; $left = @(Tree-Diff $treeNew $now); $isOld = $now[$G.Exe] -eq $treeOld[$G.Exe]
      Row $case 'the Setup was stopped' ($r.Code -eq 7) $r.Code
      Row $case 'the old program, or the new one with all its files' ($isOld -or -not $left.Count) ($left -join ', ')
      Row $case 'the old program until the last file' ($isOld -eq ($a -ne 'last'))
      $s = Start-Game $dir
      Row $case 'the game starts' ($s.Ok -and $s.Said -eq $(if ($isOld) { $oldSays } else { $newSays })) "$($s.Code) $($s.Said)"
      Row $case 'nothing dropped is gone yet' (@(There $dir $dropped).Count -eq $dropped.Count)
      $miss = @($treeOld.Keys | Where-Object { -not $now[$_] -and $dropped -notcontains $_ })
      Row $case 'no file of the old version is missing' (-not $miss.Count) ($miss -join ', ')
      $r = Run-Setup $Whole $mode $dir
      Row $case 'the next update ends well' ($r.Code -eq 0) $r.Code
      $null = Whole $case $dir
      Clean $dir
      Log "  $case`: $($left.Count) of $($treeNew.Count) files still old or missing, the program $(if ($isOld) { 'old' } else { 'new' })"
    }
  }

  # A first install stopped, then run again; one that fails and takes everything back.
  if ($Only -contains 'first') {
  $case = 'first install, stopped in the middle'; $dir = Join-Path $Work 'g\new\first'
  $r = Run-Setup $Stop 'CURRENTUSER' $dir $at['middle']
  Row $case 'the Setup was stopped' ($r.Code -eq 7) $r.Code
  if (-not $G.NoFolderCheck) { Row $case "the folder marked as the game's, no program in it" ((Test-Path -LiteralPath "$dir\$mark") -and [IO.File]::ReadAllText("$dir\$mark").Contains("game=$($G.Key)`r`n") -and -not (Test-Path -LiteralPath (Join-Path $dir $G.Exe))) }
  $r = Run-Setup $Whole 'CURRENTUSER' $dir
  $bad = @(Tree-Diff $treeNew (Tree-Of $dir))
  Row $case 'the next Setup finishes it' ($r.Code -eq 0 -and -not $bad.Count) "$($r.Code) $($bad -join ', ')"
  $un = @(Get-ChildItem -LiteralPath $dir -Filter 'unins*' | ForEach-Object { $_.Name })
  Row $case 'one uninstaller, with its list' (($un -join ' ') -eq 'unins000.dat unins000.exe') ($un -join ' ')
  # Then uninstalled, with a half-written file of a stopped update there and the player's in every folder of the
  # package's: only the player's files are left, each in its folder, and the mark.
  # What earlier versions had goes too, by name.
  $mine = @($own + 'licenses' | Select-Object -Unique | ForEach-Object { "$_\my file.txt" })
  $keep = @($stay + $mine | Select-Object -Unique)
  foreach ($f in $keep + $half + $dropped) { Put (Join-Path $dir $f) "planted $f" }
  Uninstall 'uninstalled' $dir $keep
  Clean (Join-Path $Work 'g\new')

  # An update of an earlier version uninstalled: Inno adds an update's list to the one before, with what that one deleted.
  $case = 'updated, then uninstalled'; $dir = Join-Path $Work 'g\updated'
  Run-Setup $Prev 'CURRENTUSER' $dir | Out-Null
  Run-Setup $Stop 'CURRENTUSER' $dir $at['middle'] | Out-Null
  Row $case 'a stopped update leaves the uninstaller its list' ((Get-Item -LiteralPath "$dir\unins000.dat").Length -gt 0)
  Run-Setup $Whole 'CURRENTUSER' $dir '' '/MERGETASKS="!desktopicon"' | Out-Null
  Row $case 'the desktop shortcut the update was told not to make is the earlier one' (@(Get-ChildItem -LiteralPath "$Twin\desktop" -Force).Count -eq 1)
  foreach ($f in $mine) { Put (Join-Path $dir $f) "planted $f" }
  Uninstall $case $dir $mine
  $r = Run-Setup $Whole 'CURRENTUSER' $dir
  Row $case 'the next Setup takes the folder again' ($r.Code -eq 0) $r.Code
  foreach ($f in $mine) { Remove-Item -LiteralPath (Join-Path $dir $f) }
  Uninstall 'installed again, then uninstalled' $dir @()
  Clean $dir

  # An update stopped and then uninstalled, by the list of the Setup before it: the player's files stay.
  $case = 'update stopped, then uninstalled'; $dir = Join-Path $Work 'g\stopped'
  Run-Setup $Whole 'CURRENTUSER' $dir | Out-Null
  Run-Setup $Stop 'CURRENTUSER' $dir $at['middle'] | Out-Null
  foreach ($f in $keep) { Put (Join-Path $dir $f) "planted $f" }
  Uninstall $case $dir $keep
  Row $case "the player's files as they were" (-not @($keep | Where-Object { $p = Join-Path $dir $_; -not (Test-Path -LiteralPath $p) -or [IO.File]::ReadAllText($p) -ne "planted $_" }).Count)
  Clean $dir

  # The player's install folder a link to another place: the link stays, and what it leads to.
  foreach ($mode in $(if ($G.Links) { 'CURRENTUSER', 'ALLUSERS' })) {
    $case = "$mode, install a link, then uninstalled"; $dir = Join-Path $Work "g\link-$mode"; $to = Join-Path $Work "elsewhere-$mode"
    Run-Setup $Whole $mode $dir | Out-Null
    if (Test-Path -LiteralPath "$dir\install") { [IO.Directory]::Delete("$dir\install") }
    foreach ($empty in $true, $false) {
      New-Item -ItemType Directory -Force $to | Out-Null
      if (-not $empty) { Put "$to\ORIGINAL.DAT" 'planted'; Run-Setup $Whole $mode $dir | Out-Null }
      if (-not (Test-Path -LiteralPath "$dir\install")) { New-Item -ItemType Junction -Path "$dir\install" -Target $to | Out-Null }
      $null = Run-Uninstall $(if ($mode -eq 'ALLUSERS') { $Keys[1] } else { $Keys[0] })
      $left = @(Get-ChildItem -LiteralPath $dir -Force -ErrorAction SilentlyContinue | ForEach-Object { $_.Name } | Sort-Object)
      Row $case "only the link and the mark left, $(if ($empty) { 'nothing' } else { 'a file' }) behind it" (($left -join ' ') -eq "install $mark" -and ($empty -or (Test-Path -LiteralPath "$to\ORIGINAL.DAT"))) ($left -join ', ')
    }
    if (Test-Path -LiteralPath "$dir\install") { [IO.Directory]::Delete("$dir\install") }
    Clean $dir
  }

  # The breaks: the uninstaller of the Setup before. Where that one deleted a folder whole, a player's file goes with it;
  # where its list was added to the earlier ones (before the mend), a folder that kept a player's file once stays.
  $before = [regex]::Match($textBefore, '(?ms)^\[UninstallDelete\].*?(?=^\[)').Value
  $deletes = $before -match '(?m)^Type: filesandordirs; Name: "\{app\}\\'
  if (-not $deletes) { Log "  the break 'the uninstaller before deletes a player's file' doesn't apply to $($G.Name): that Setup deleted no folder whole" }
  if ($deletes) {
    $dir = Join-Path $Work 'g\before'
    Run-Setup $WholeBefore 'CURRENTUSER' $dir | Out-Null
    foreach ($f in $mine) { Put (Join-Path $dir $f) "planted $f" }
    $null = Run-Uninstall
    $gone = @($mine | Where-Object { -not (Test-Path -LiteralPath (Join-Path $dir $_)) })
    Row 'break' "the uninstaller before deletes a player's file" ($gone.Count -gt 0)
    Log "  break: the uninstaller before deletes $($gone -join ', ')"
    Clean $dir
  } elseif ($textBefore -notmatch '(?m)^UninstallLogMode=overwrite') {
    $dir = Join-Path $Work 'g\before'
    Run-Setup $WholeBefore 'CURRENTUSER' $dir | Out-Null
    foreach ($f in $mine) { Put (Join-Path $dir $f) "planted $f" }
    $null = Run-Uninstall
    Run-Setup $WholeBefore 'CURRENTUSER' $dir | Out-Null
    foreach ($f in $mine) { Remove-Item -LiteralPath (Join-Path $dir $f) }
    $null = Run-Uninstall
    $left = @(Get-ChildItem -LiteralPath $dir -Recurse -Force -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName.Substring($dir.Length + 1) })
    Row 'break' 'the uninstaller before leaves the folder' ($left.Count -gt 0)
    Log "  break: the uninstaller before leaves $($left -join ', ')"
    Clean $dir
  }
  }
  if ($Only -contains 'failed') {
  $case = 'first install, failed'; $dir = Join-Path $Work 'g\failed\first'
  $r = Run-Setup $Fail 'CURRENTUSER' $dir
  Row $case 'the Setup failed' ($r.Code -ne 0) $r.Code
  $rest = @(Get-ChildItem -LiteralPath (Join-Path $Work 'g') -Recurse -Force | Where-Object { $_.FullName -like '*\failed*' } | ForEach-Object { $_.FullName.Substring($Work.Length) })
  Row $case 'nothing left of it' (-not $rest.Count) ($rest -join ', ')
  Clean (Join-Path $Work 'g\failed')
  }

  # The break: the Setup before the fix, by the same rules.
  # Other games' files in this game's folder: only an earlier package's of ours go, and only while no copy of that game is
  # there: its Setup's (for one user or all), the launcher's, one unpacked there that ran.
  if ($Others.Count -and $Only -contains 'shared') {
    $dir = Join-Path $Work 'g\shared'
    Run-Setup $Prev 'CURRENTUSER' $dir | Out-Null
    $notOurs = @('mw1data\mine.txt')
    function Shared([string]$case, [string]$exe, [string]$after, [string[]]$kept) {
      foreach ($f in $Others.Files) { Put (Join-Path $dir $f) "known $f" }
      foreach ($f in $notOurs) { Put (Join-Path $dir $f) "planted $f" }
      $null = Run-Setup $exe 'CURRENTUSER' $dir $after
      $there = @(There $dir $Others.Files)
      Row "shared folder, $case" 'the right files stay' (-not (Compare-Object @($there + '') @($kept + ''))) "there: $($there -join ', ')"
      Row "shared folder, $case" "a file that isn't ours stays" (@(There $dir $notOurs).Count -eq $notOurs.Count)
    }
    function Register([string]$key) { New-Item -Path $key -Force | Out-Null; New-ItemProperty -Path $key -Name InstallLocation -Value "$dir\" | Out-Null }
    Shared 'stopped before the program' $Stop $at['last but one'] @($Others.Files)
    Shared 'no copy of the others' $Whole '' @()
    foreach ($o in $Others) {
      foreach ($hive in 'HKCU', 'HKLM') {
        $key = "$hive`:\$Uninstall\{$($o.Stand)}_is1"; Register $key
        Shared "$($o.Key) registered in $hive" $Whole '' $o.Files
        if ($hive -eq 'HKCU') {
          foreach ($f in $o.Files) { Put (Join-Path $dir $f) "known $f" }
          $null = Run-Setup $WholeBefore 'CURRENTUSER' $dir
          Row "shared folder, break: $($o.Key) registered" 'the Setup before deletes it' (-not @(There $dir $o.Files).Count)
        }
        Remove-Item $key -Recurse -Force
      }
      Put (Join-Path $dir 'rebuild-game.txt') "# x`r`ngame=$($o.Key)`r`ntag=x`r`n"
      Shared "$($o.Key) put there by the launcher" $Whole '' $o.Files
      Remove-Item -LiteralPath (Join-Path $dir 'rebuild-game.txt')
      $rec = Join-Path $Twin "appdata\$($o.User)\rebuild-program.txt"
      Put $rec "# x`ngame=$($o.Key)`nprogram=$dir\$($o.Files[0])`nversion=x`n"
      Shared "$($o.Key) unpacked there" $Whole '' $o.Files
      Remove-Item -LiteralPath $rec
    }
    Clean $dir
  }

  if ($Only -contains 'break') {
  $case = 'break: the Setup before'; $dir = Join-Path $Work 'g\break'
  Run-Setup $Prev 'CURRENTUSER' $dir | Out-Null; Plant $dir
  $r = Run-Setup $StopBefore 'CURRENTUSER' $dir $G.Exe
  $now = Tree-Of $dir; $left = @(Tree-Diff $treeNew $now)
  Row $case 'a new program without all its files' ($r.Code -eq 7 -and $now[$G.Exe] -eq $treeNew[$G.Exe] -and $left.Count -gt 0) $r.Code
  $lost = @(Lost $dir); $gone = @($treeOld.Keys | Where-Object { -not $now[$_] })
  if ($G.Emptied) { Row $case "a player's file and the old version's files gone from the start" ($lost.Count -gt 0 -and $gone.Count -gt 0) }
  Log "  $case, stopped after $($G.Exe): $($left.Count) of $($treeNew.Count) files old or missing, $($gone.Count) of the old version's gone, the player's gone: $($lost -join ', ')"
  Clean $dir
  if (-not $G.NoFolderCheck) {
    $dir = Join-Path $Work 'g\break2'
    $r = Run-Setup $StopBefore 'CURRENTUSER' $dir $at['middle']
    $r = Run-Setup $WholeBefore 'CURRENTUSER' $dir
    Row $case 'a stopped first install refused by the next Setup' ($r.Code -ne 0 -and $r.Log.Contains('refused')) $r.Code
    Clean $dir
  }
  }
} finally {
  Clean (Join-Path $Work 'g')
  Check-Real 'end'
  foreach ($k in $Keys + $OtherKeys) { if (Test-Path $k) { Row 'end' 'no stand-in registration left' $false $k } }
  $env:TEMP = $RealTemp; $env:TMP = $RealTemp
  $bad = @($results | Where-Object { -not $_.Ok })
  Log ("{0}: {1} checks, {2} failed, {3} Setups run, {4:N0} s" -f $G.Key, $results.Count, $bad.Count, $runs, $clock.Elapsed.TotalSeconds)
  foreach ($b in $bad) { Log "  FAIL  $($b.Case): $($b.Name)" }
}
exit $(if ($bad.Count) { 1 } else { 0 })
