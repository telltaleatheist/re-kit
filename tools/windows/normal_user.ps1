# A game installed for all users and played by a normal user, headless, for any game of the family. An all-users copy's
# folder can't be written by the player: a program that writes there works in every elevated check and fails for them.
# The launcher has had this check since 2.5.4 (its setup_cases.ps1, case 24); this one is for the games.
#
#   normal_user.ps1 -Work <empty folder under E:\claude-files\scratch> -Game <its setup_cases\<key>.psd1> -Repo <its checkout>
#                   -IssBefore <the last release's installer.iss> -Old <the last release's package folder>
#                   -New <this release's package folder> -Copy <a player's copy of the game: a file or a folder>
#                   [-Needs @{ mw3 = <a folder> }] (other games' copies it plays from) [-OldVersion 1.0.0] [-NewVersion 1.0.1] [-StandIn <AppId>] [-Iscc <iscc.exe>]
#
# In order: the old version installed for all users; the break, the player's folder inside the program's, where a normal
# user's setup fails and an administrator's works; a normal user sets the game up and starts it; the update; the
# player's files and folder as they were, the game started again; another player's first setup and start; a Setup for
# one user refused; the uninstall.
#
# The normal user is restricted.ps1's: this user's token with Administrators deny-only at Medium integrity; no account
# is made. The Setups run elevated, as after the administrator prompt. A normal user's uninstall or in-game update isn't
# run: each would ask for the administrator on the computer's own screen.
#
# Every Setup is a twin (twin_safe.ps1): a stand-in AppId, its shortcuts and user folders under -Work, always /DIR in a
# folder under -Work that has Program Files' own access rules. The real places are listed before and after
# (real-before.txt, real-after.txt): a change fails the run. Run it in an administrator shell.
#
# The game's .psd1, Normal ({copy}, {user}, the player's stand-in folder, {work} and -Needs' names are filled in):
#   Setup, Start, Status  the arguments of a first setup, of a headless start that ends by itself, and of its --status
#   Env, StartEnv         variables for every run, for the start ('' unsets one)
#   Files                 small files put in {work} first
#   Proof                 a file the start makes; or Said, words it says (in the file Log, when given)
#   Stop                  for a game that doesn't end by itself: it is stopped once its Proof is there
#   Reaches, Ends         for a game that can't get to its first screen here: how far it gets, its exit code there
#   Writable              the program folder's folders every user may change (install)
param(
  [Parameter(Mandatory = $true)][string]$Work,
  [Parameter(Mandatory = $true)][string]$Game,
  [Parameter(Mandatory = $true)][string]$Repo,
  [Parameter(Mandatory = $true)][string]$IssBefore,
  [Parameter(Mandatory = $true)][string]$Old,
  [Parameter(Mandatory = $true)][string]$New,
  [Parameter(Mandatory = $true)][string]$Copy,
  [hashtable]$Needs = @{},
  [string]$OldVersion = '1.0.0',
  [string]$NewVersion = '1.0.1',
  [string]$StandIn = '',
  [string]$Iscc = "$env:LOCALAPPDATA\Programs\Inno Setup 7\ISCC.exe"
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'twin_safe.ps1')
. (Join-Path $PSScriptRoot 'restricted.ps1')
$clock = [Diagnostics.Stopwatch]::StartNew()
$Utf8 = New-Object Text.UTF8Encoding $false
$G = Import-PowerShellDataFile -LiteralPath $Game
foreach ($k in 'Key', 'Exe', 'AppId', 'Iss', 'Define', 'User', 'Normal') { if (-not $G[$k]) { throw "$Game has no $k" } }
$How = $G.Normal
if (-not $Work.StartsWith('E:\claude-files\scratch\', 'OrdinalIgnoreCase')) { throw 'Work goes under E:\claude-files\scratch' }
if ((Test-Path $Work) -and @(Get-ChildItem -Force $Work).Count) { throw "$Work is not empty" }
if (-not ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole('Administrators')) { throw 'an administrator shell is needed' }
New-Item -ItemType Directory -Force $Work | Out-Null
function Log([string]$s) { Write-Host $s; Add-Content -LiteralPath (Join-Path $Work 'normal-user.log') -Value $s -Encoding UTF8 }

# The stand-in AppId, one a game, another than stopped_setup_cases.ps1's.
if (-not $StandIn) {
  $nth = [array]::IndexOf(@('mw3', 'pm', 'mw1', 'mw1r', 'chi', 'chr', 'mcg'), $G.Key) + 1
  if (-not $nth) { throw "no stand-in AppId for $($G.Key): give -StandIn" }
  $StandIn = 'B7E5F217-1A2B-4C3D-8E4F-5A6B7C8D9E{0:X2}' -f (0x20 + $nth)
}
if ($StandIn -notmatch '^B7E5F[0-9A-F]{3}(-[0-9A-F]{4}){3}-[0-9A-F]{12}$') { throw "a stand-in AppId starts with B7E5F: $StandIn" }
$Uninstall = 'SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall'
$Keys = @("HKLM:\$Uninstall\{$StandIn}_is1", "HKCU:\$Uninstall\{$StandIn}_is1", "HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\{$StandIn}_is1")
foreach ($k in $Keys) { if (Test-Path $k) { throw "a stand-in registration is left from an earlier run: $k" } }

# --- What everything started here inherits ----------------------------------------------------------------------
$Twin = Join-Path $Work 'twin'
$RealLocal = $env:LOCALAPPDATA
$also = @("$RealLocal\Programs\BattleTech", "$RealLocal\BattleTech", "$env:ProgramFiles\BattleTech", "${env:ProgramFiles(x86)}\BattleTech")
$before = Watch-Lines @('B7E5F') $also @('BattleTech')
[IO.File]::WriteAllLines("$Work\real-before.txt", $before)
New-Item -ItemType Directory -Force "$Work\temp", "$Work\local", "$Work\logs" | Out-Null
$envs = @{ TEMP = "$Work\temp"; TMP = "$Work\temp"; SDL_VIDEO_DRIVER = 'dummy'; SDL_AUDIO_DRIVER = 'dummy'; RE_KIT_TEST = '1'
           MW3_COUNTS_TO = 'http://127.0.0.1:9'; MW3_REPORT_TO = 'http://127.0.0.1:9' }
$saved = @{ APPDATA = $env:APPDATA; LOCALAPPDATA = $env:LOCALAPPDATA }
foreach ($k in $envs.Keys) { $saved[$k] = [Environment]::GetEnvironmentVariable($k); Set-Item "env:$k" $envs[$k] }
$UserSid = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
& icacls $Work /grant "*${UserSid}:(OI)(CI)M" | Out-Null  # made elevated; the normal user writes here

$fails = @(); $count = 0
function Check([string]$name, [bool]$ok, [string]$more = '') {
  $script:count++
  if ($ok) { Log "    ok    $name" } else { $script:fails += $name; Log "    FAIL  $name$(if ($more) { ": $more" })" }
}

# --- The Setups --------------------------------------------------------------------------------------------------
$issRel = $G.Iss.Replace('/', '\'); $issDir = Split-Path -Parent $issRel; $top = $issDir.Substring(0, $issDir.LastIndexOf('\'))
$tree = Join-Path $Work 'iss'  # what an installer.iss reads beside it
New-Item -ItemType Directory -Force (Join-Path $tree (Split-Path -Parent $top)) | Out-Null
Copy-Item -Recurse (Join-Path $Repo $top) (Join-Path $tree $top)
function Build([string]$name, [string]$file, [string]$dist, [string]$version) {
  $t = Twin-Iss ([IO.File]::ReadAllText($file)) $Twin
  if (-not $t.Contains('Compression=lzma2/max')) { throw "$file has no Compression line to turn off" }
  $t = $t.Replace('Compression=lzma2/max', 'Compression=none').Replace('SolidCompression=yes', 'SolidCompression=no')
  $iss = Join-Path (Join-Path $tree $issDir) "$name.iss"; $out = Join-Path $Work "setups\$name"
  New-Item -ItemType Directory -Force $out | Out-Null
  [IO.File]::WriteAllText($iss, $t, (New-Object Text.UTF8Encoding $true))
  $a = @('/Qp', "/O$out", "/DDist=$dist", "/DAppVersion=$version", "/D$($G.Define)=$StandIn") + @($G.Defines | Where-Object { $_ }) + @($iss)
  $p = Start-Process -FilePath $Iscc -ArgumentList (($a | ForEach-Object { "`"$_`"" }) -join ' ') -PassThru -Wait -WindowStyle Hidden -RedirectStandardOutput "$Work\logs\iscc-$name.txt" -RedirectStandardError "$Work\logs\iscc-$name-err.txt"
  if ($p.ExitCode) { Get-Content "$Work\logs\iscc-$name.txt", "$Work\logs\iscc-$name-err.txt" | ForEach-Object { Log "  iscc: $_" }; throw "iscc $name failed" }
  return @(Get-ChildItem -LiteralPath $out -Filter *.exe)[0].FullName
}

# --- Running -----------------------------------------------------------------------------------------------------
$Pf = Join-Path $Work 'pf'; $App = Join-Path $Pf "BattleTech\$(Split-Path -Leaf $G.User)"
function Elevated([string]$exe, [string]$line, [string]$tag) {
  $p = Start-Process -FilePath $exe -ArgumentList $line -Wait -PassThru -WindowStyle Hidden
  Log "  $tag`: exit $($p.ExitCode)"
  return $p.ExitCode
}
function Setup-Line([string]$mode, [string]$dir, [string]$tag) { return "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /$mode /DIR=`"$dir`" /LOG=`"$Work\logs\$tag.log`"" }
$script:Player = Join-Path $Twin "appdata\$($G.User)"
function Fill([string]$s) { foreach ($k in $Needs.Keys) { $s = $s.Replace("{$k}", "$Work\copy\$k") }; return $s.Replace('{copy}', $script:PlayersCopy).Replace('{user}', $script:Player).Replace('{work}', $Work) }
$runs = 0
# The game's program as the normal user, or as the administrator this shell is: its exit code; its words in $Said.
function Run-Game([string[]]$argv, [string]$tag, [hashtable]$more = @{}, [string]$until = '', [switch]$AsAdmin) {
  $script:runs++; $tag = 'logs\{0:D2}-{1}' -f $script:runs, $tag
  $env:APPDATA = $script:Player.Substring(0, $script:Player.Length - $G.User.Length - 1); $env:LOCALAPPDATA = "$Work\local"
  $set = @{}; foreach ($e in @($How.Env, $more) | Where-Object { $_ }) { foreach ($k in $e.Keys) { $set[$k] = Fill $e[$k] } }
  $was = @{}; foreach ($k in $set.Keys) { $was[$k] = [Environment]::GetEnvironmentVariable($k); [Environment]::SetEnvironmentVariable($k, $set[$k]) }  # '' unsets one
  try {
    $exe = Join-Path $App $G.Exe; $a = @($argv | ForEach-Object { Fill $_ })
    if ($AsAdmin) {
      $p = Start-Process -FilePath $exe -ArgumentList (($a | ForEach-Object { "`"$_`"" }) -join ' ') -WorkingDirectory $App -PassThru -WindowStyle Hidden -RedirectStandardOutput "$Work\$tag-out.txt" -RedirectStandardError "$Work\$tag-err.txt"
      $null = $p.Handle; $code = -1
      if ($p.WaitForExit(900000)) { $code = $p.ExitCode } else { Stop-Process -Id $p.Id -Force }
      $script:Said = [IO.File]::ReadAllText("$Work\$tag-out.txt") + [IO.File]::ReadAllText("$Work\$tag-err.txt")
    } else { $code = Start-Restricted $exe $a $App $tag 900 -until $until; $script:Said = $RestrictedOut }
  } finally {
    foreach ($k in $was.Keys) { [Environment]::SetEnvironmentVariable($k, $was[$k]) }
    foreach ($k in 'APPDATA', 'LOCALAPPDATA') { Set-Item "env:$k" $saved[$k] }
  }
  return $code
}
function Tail() { $t = ($script:Said -replace '\s+', ' ').Trim(); return $t.Substring([Math]::Max(0, $t.Length - 500)) }
function Lines-Of([string]$dir, [string[]]$skip = @()) {  # path and sum of every file, the skipped folders left out
  $out = @(foreach ($f in Get-ChildItem -LiteralPath $dir -Recurse -Force -File -ErrorAction SilentlyContinue) {
    $rel = $f.FullName.Substring($dir.Length + 1)
    if (-not ($skip | Where-Object { $rel.StartsWith("$_\", 'OrdinalIgnoreCase') })) { "$rel $((Get-FileHash -LiteralPath $f.FullName).Hash)" }
  })
  return @($out | Sort-Object)
}
function Changed([string[]]$a, [string[]]$b) { return @(Compare-Object @($a + '') @($b + '') | ForEach-Object { "$(if ($_.SideIndicator -eq '<=') { 'was' } else { 'now' }) $($_.InputObject)" }) }
$Writable = @($(if ($How.Writable) { $How.Writable } else { 'install' }))
function First-Setup([string]$who) {
  $was = Lines-Of $App $Writable
  $code = Run-Game $How.Setup 'setup'
  Check "$who`: the first setup works" ($code -eq 0) "$code $(Tail)"
  $d = Changed $was (Lines-Of $App $Writable)
  Check "$who`: it wrote nothing in the program's folder" (-not $d.Count) ($d -join '; ')
  foreach ($p in "$App\install", "$($script:Player)\install") {
    $f = @(Get-ChildItem -LiteralPath $p -Recurse -Force -File -ErrorAction SilentlyContinue)
    if ($f.Count) { Log ("  the game's files: {0} in {1}, {2:N0} MB" -f $f.Count, $p.Substring($Work.Length), (($f | Measure-Object Length -Sum).Sum / 1MB)) }
  }
}
function Start-It([string]$who, [string]$version) {
  $proof = if ($How.Proof) { Fill $How.Proof } else { '' }
  if ($proof -and (Test-Path -LiteralPath $proof)) { Remove-Item -LiteralPath $proof }
  $was = Lines-Of $App $Writable
  $code = Run-Game $How.Start 'start' $(if ($How.StartEnv) { $How.StartEnv } else { @{} }) $(if ($How.Stop) { $proof } else { '' })
  $text = if ($How.Log) { $l = Fill $How.Log; if (Test-Path -LiteralPath $l) { [IO.File]::ReadAllText($l) } else { '' } } else { $script:Said }
  $there = if ($proof) { Test-Path -LiteralPath $proof } else { $text -match $How.Said }
  Check "$who`: $version starts and $(if ($How.Reaches) { $How.Reaches } else { 'reaches its first screen' })" ($code -eq [int]$How.Ends -and $there) "$code $(Tail) $($text.Substring([Math]::Max(0, $text.Length - 600)))"
  $code = Run-Game $(if ($How.Status) { $How.Status } else { '--status' }) 'status'
  Check "$who`: its status says ready" ($code -eq 0 -and $script:Said -match '"state":\s*"ready"') "$code $(Tail)"
  $d = Changed $was (Lines-Of $App $Writable)
  Check "$who`: the start wrote nothing in the program's folder" (-not $d.Count) ($d -join '; ')
}
function Installed([string]$version, [string]$dist) {
  $k = if (Test-Path $Keys[0]) { Get-ItemProperty $Keys[0] }
  Check "$version registered for all users, once" ($k -and $k.DisplayVersion -eq $version -and -not (Test-Path $Keys[1]) -and -not (Test-Path $Keys[2])) "$($k.DisplayVersion)"
  $want = Lines-Of $dist; $have = Lines-Of $App
  $bad = @($want | Where-Object { $have -notcontains $_ })
  Check "$version all in ($($want.Count) files)" (-not $bad.Count) ($bad -join '; ')
}

try {
  $acl = New-Object Security.AccessControl.DirectorySecurity
  $acl.SetSecurityDescriptorSddlForm((Get-Acl $env:ProgramFiles).Sddl, 'Access')
  New-Item -ItemType Directory $Pf | Out-Null
  Set-Acl -LiteralPath $Pf -AclObject $acl
  $script:PlayersCopy = Join-Path $Work "copy\$(Split-Path -Leaf $Copy)"
  New-Item -ItemType Directory "$Work\copy" | Out-Null; Copy-Item -Recurse -LiteralPath $Copy $script:PlayersCopy
  foreach ($k in $Needs.Keys) { Copy-Item -Recurse -LiteralPath $Needs[$k] "$Work\copy\$k" }
  foreach ($f in @($How.Files | Where-Object { $_ } | ForEach-Object { $_.Keys })) { $p = Join-Path $Work $f; New-Item -ItemType Directory -Force (Split-Path -Parent $p) | Out-Null; [IO.File]::WriteAllText($p, $How.Files[$f], $Utf8) }
  $SetupOld = Build 'old' $IssBefore $Old $OldVersion; $SetupNew = Build 'new' (Join-Path $Repo $issRel) $New $NewVersion
  Log ("{0}: {1} to {2}, stand-in AppId {3}, built in {4:N0} s; {5} real places listed" -f $G.Name, $OldVersion, $NewVersion, $StandIn, $clock.Elapsed.TotalSeconds, $before.Count)

  Log "$OldVersion for all users"
  $null = Elevated $SetupOld (Setup-Line 'ALLUSERS' $App 'install') 'the Setup'
  Installed $OldVersion $Old

  Log 'the normal user'
  $null = Start-Restricted "$env:windir\System32\whoami.exe" @('/groups', '/fo', 'csv') $Work 'logs\whoami' 60
  $adm = @($RestrictedOut -split "`r?`n" | Where-Object { $_.Contains('S-1-5-32-544') })
  Check 'no administrator, Medium integrity' ($adm.Count -eq 1 -and $adm[0] -match 'deny only' -and $RestrictedOut.Contains('S-1-16-8192') -and -not $RestrictedOut.Contains('S-1-16-12288'))
  function As-User([string]$raw) { return Start-Restricted "$env:windir\System32\cmd.exe" @() $Work 'logs\cmd' 60 $raw }
  $null = As-User "/c echo x> `"$App\probe.txt`" & mkdir `"$App\install.new`" & del `"$App\$($G.Exe)`""
  Check "can't write, make a folder or delete in the program's folder" (-not (Test-Path -LiteralPath "$App\probe.txt") -and -not (Test-Path -LiteralPath "$App\install.new") -and (Test-Path -LiteralPath "$App\$($G.Exe)"))
  $null = As-User "/c reg add `"HKLM\$Uninstall\{$StandIn}_is1`" /v probe /d x /f"
  Check "can't change the registration" (-not (Get-ItemProperty $Keys[0]).probe)

  # Before anything is in install\, which a copy an administrator starts may use.
  Log "the break: the player's folder inside the program's"
  $first = $script:Player; $script:Player = "$App\$($G.User)"; $clean = Lines-Of $App
  $code = Run-Game $How.Setup 'break-user'
  Check 'break: the first setup fails for a normal user' ($code -ne 0 -and -not (Test-Path -LiteralPath $script:Player)) "$code $(Tail)"
  Log "  it says: $(Tail)"
  New-Item -ItemType Directory -Force $script:Player | Out-Null
  $code = Run-Game $How.Setup 'break-admin' -AsAdmin
  Check 'break: the same works for an administrator, and the folder check sees it' ($code -eq 0 -and (Changed $clean (Lines-Of $App)).Count) "$code $(Tail)"
  Remove-Item -LiteralPath "$App\$(($G.User -split '\\')[0])" -Recurse -Force
  Get-ChildItem -LiteralPath "$App\install" -Force | ForEach-Object { Remove-Item -LiteralPath $_.FullName -Recurse -Force }
  $d = Changed $clean (Lines-Of $App)
  Check "the break's files gone again" (-not $d.Count) ($d -join '; ')
  $script:Player = $first

  First-Setup 'player'
  Start-It 'player' $OldVersion
  # The player's own files: in their folder and install\ as the player makes them, in the package's own as an administrator does.
  $null = As-User "/c mkdir `"$($script:Player)\saves`" & echo mine> `"$($script:Player)\saves\my own.sav`" & echo mine> `"$App\install\my own.txt`""
  $own = @(@($G.Own) + 'licenses' | Select-Object -Unique | ForEach-Object { "$App\$_\my own.txt" }) + "$App\my own.txt"
  foreach ($f in $own) { [IO.File]::WriteAllText($f, 'mine') }
  $mine = @("$($script:Player)\saves\my own.sav", "$App\install\my own.txt") + $own
  function Kept([string]$when) {
    $bad = @($mine | Where-Object { -not (Test-Path -LiteralPath $_) -or [IO.File]::ReadAllText($_).Trim() -ne 'mine' })
    Check "the player's $($mine.Count) added files kept ($when)" (-not $bad.Count) ($bad -join ', ')
    $d = Changed $playerWas (Lines-Of $script:Player)
    Check "the player's folder as it was, $($playerWas.Count) files ($when)" (-not $d.Count) (@($d | Select-Object -First 10) -join '; ')
  }
  $playerWas = Lines-Of $script:Player
  $installWas = Lines-Of "$App\install"

  Log "the update to $NewVersion"
  $null = Elevated $SetupNew (Setup-Line 'ALLUSERS' $App 'update') 'the Setup'
  Installed $NewVersion $New
  Kept 'the update'
  Check "install\ as it was, $($installWas.Count) files" (-not (Changed $installWas (Lines-Of "$App\install")).Count)
  Start-It 'player' $NewVersion

  Log 'another player on the same computer'
  $first = $script:Player; $script:Player = Join-Path $Twin "appdata2\$($G.User)"
  $null = As-User "/c mkdir `"$($script:Player)`""
  First-Setup 'second player'
  Start-It 'second player' $NewVersion

  Log 'a Setup for one user beside it, by the normal user'
  $code = Start-Restricted $SetupNew @() $Work 'logs\one-user' 300 (Setup-Line 'CURRENTUSER' "$Work\second" 'one-user')
  $why = Get-Content -LiteralPath "$Work\logs\one-user.log" -Raw
  Check 'refused for the all-users copy, nothing installed' ($code -ne 0 -and $why.Contains('already installed for everyone on this computer') -and -not (Test-Path -LiteralPath "$Work\second") -and -not (Test-Path $Keys[1])) "$code"

  Log 'the uninstall'
  $script:Player = $first
  $playerWas = Lines-Of $script:Player
  $un = (Get-ItemProperty $Keys[0]).UninstallString.Trim('"')
  if (-not $un.StartsWith("$App\", 'OrdinalIgnoreCase')) { throw "an uninstaller outside the stand-in: $un" }
  $code = Elevated $un '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART' 'the uninstaller'
  for ($i = 0; $i -lt 120 -and ((Test-Path $Keys[0]) -or (Test-Path -LiteralPath $un)); $i++) { Start-Sleep -Milliseconds 250 }
  Check 'it ends without an error and unregisters' ($code -eq 0 -and -not (Test-Path $Keys[0]))
  Kept 'the uninstall'
  $rest = @((Lines-Of $App $Writable) | ForEach-Object { $_.Substring(0, $_.LastIndexOf(' ')) } | Sort-Object)
  $want = @($own | ForEach-Object { $_.Substring($App.Length + 1) }) + 'rebuild-game-folder.txt'
  Check "of the program only the added files and the folder's mark are left" (-not (Compare-Object $rest $want)) ($rest -join ', ')
  $links = @(Get-ChildItem -LiteralPath "$Twin\desktop", "$Twin\programs" -Force | ForEach-Object { $_.Name })
  Check 'no shortcut left' (-not $links.Count) ($links -join ', ')
} catch {
  $fails += 'the run'; Log "    FAIL  $($_.Exception.Message) $($_.InvocationInfo.PositionMessage)"
} finally {
  foreach ($k in $saved.Keys) { if ($null -eq $saved[$k]) { Remove-Item "env:$k" -ErrorAction SilentlyContinue } else { Set-Item "env:$k" $saved[$k] } }
  foreach ($k in $Keys) { if (Test-Path $k) { $fails += "$k left"; Log "    FAIL  a stand-in registration was left, removed now: $k"; Remove-Item $k -Recurse -Force } }
  foreach ($d in $Pf, "$Work\copy", $Twin, "$Work\setups", "$Work\iss", "$Work\temp", "$Work\local") { if (Test-Path -LiteralPath $d) { Remove-Item -LiteralPath $d -Recurse -Force } }
  $after = Watch-Lines @('B7E5F') $also @('BattleTech')
  [IO.File]::WriteAllLines("$Work\real-after.txt", $after)
  $d = @(Watch-Diff $before $after)
  Check "no real place changed ($($before.Count) before, $($after.Count) after)" (-not $d.Count) ($d -join '; ')
  $left = @(Get-ChildItem -LiteralPath $Work -Force -Name | Where-Object { $_ -in 'pf', 'copy', 'twin', 'setups', 'iss', 'temp', 'local' })
  Check 'nothing of the stand-in left' (-not $left.Count) ($left -join ', ')
  Log ("{0}: {1} checks, {2} failed, {3:N0} s" -f $G.Key, $count, $fails.Count, $clock.Elapsed.TotalSeconds)
}
exit $(if ($fails.Count) { 1 } else { 0 })
