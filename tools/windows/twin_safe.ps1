# Dot-sourced by the Setup twins' case scripts (old_install_cases.ps1, standard_user.ps1, setup_cases.ps1): a twin writes no real place
# of the player's, even for a moment (2026-11-30: a game Setup's twin wrote the real battletech-root.txt and the real
# "MechWarrior 3" shortcuts, which the scripts only put back after each run).
#
# Twin-Iss: the twin's copy of an installer.iss with every per-user place it writes moved under <Dir>: {userappdata}
# (the family record, the game's user folder, the taskbar pins it reads), {autoprograms} and {autodesktop} (its
# shortcuts, made and deleted by name). A constant it doesn't move (another Start menu, documents, startup) stops the
# run: this list is all the six Setups use. The release's .iss is never changed.
# -ByMode (the launcher's Setup, which runs in both modes and handles the other mode's shortcuts): this user's and all
# users' Start menu and desktop each get their own folder (<Dir>\user, <Dir>\common), {autoprograms} and {autodesktop}
# follow the install mode at run time (a [Code] function, TwinAuto), and {commonappdata} (its swap folder) goes to
# <Dir>\commonappdata.
#
# Watch-Lines: every real place a twin could write, as lines (path, size, time, sum): the Start menu's Programs (this
# user's and all users'), both desktops, the taskbar pins, %APPDATA%\BattleTech (the family record, the games' user
# folders) and %ProgramData%\BattleTech, and every Uninstall key's name and values (HKLM, its 32-bit view, HKCU) but the
# twin's own stand-ins. Watch-Diff gives what changed; a case script fails the run on any line, before it puts anything back.
# -Also adds folders to watch as if they were real ones (a break: a twin's own folder, never a real write).

$TwinRefused = @('{userprograms}', '{commonprograms}', '{userdesktop}', '{commondesktop}', '{group}', '{userstartmenu}',
                 '{commonstartmenu}', '{autostartmenu}', '{userstartup}', '{commonstartup}', '{autostartup}', '{commonappdata}',
                 '{autoappdata}', '{localappdata}', '{userdocs}', '{commondocs}', '{autodocs}', '{usersavedgames}', '{sendto}',
                 '{userfavorites}', '{commonfavorites}', '{autofavorites}', '{usertemplates}', '{commontemplates}', '{autotemplates}')

function Twin-Iss([string]$text, [string]$dir, [switch]$ByMode) {
  if ($dir.Contains("'") -or $dir.Contains('{') -or $dir.Contains('"')) { throw "Twin-Iss: $dir has a quote or a brace" }
  if ($ByMode) {
    $map = [ordered]@{ '{userappdata}' = 'appdata'; '{commonappdata}' = 'commonappdata'
                       '{userprograms}' = 'user\programs'; '{commonprograms}' = 'common\programs'
                       '{userdesktop}' = 'user\desktop'; '{commondesktop}' = 'common\desktop' }
    $auto = @{ '{autoprograms}' = '{code:TwinAuto|programs}'; '{autodesktop}' = '{code:TwinAuto|desktop}' }
  } else {
    $map = [ordered]@{ '{userappdata}' = 'appdata'; '{autoprograms}' = 'programs'; '{autodesktop}' = 'desktop' }
    $auto = @{}
  }
  $moved = @($map.Keys) + @($auto.Keys)
  $low = $text.ToLowerInvariant()
  foreach ($c in $TwinRefused) { if ($moved -notcontains $c -and $low.Contains($c)) { throw "Twin-Iss: the .iss uses $c, which a twin does not move: add it to twin_safe.ps1" } }
  if (-not $low.Contains('{autoprograms}')) { throw 'Twin-Iss: no {autoprograms} in the .iss: not an installer.iss of ours?' }
  foreach ($c in $map.Keys) {
    $to = Join-Path $dir $map[$c]
    New-Item -ItemType Directory -Force $to | Out-Null
    $text = [regex]::Replace($text, [regex]::Escape($c), $to.Replace('$', '$$'), 'IgnoreCase')
  }
  foreach ($c in $auto.Keys) { $text = [regex]::Replace($text, [regex]::Escape($c), $auto[$c], 'IgnoreCase') }
  if ($ByMode) {
    foreach ($m in 'user', 'common') { foreach ($k in 'programs', 'desktop') { New-Item -ItemType Directory -Force (Join-Path $dir "$m\$k") | Out-Null } }
    $fn = "function TwinAuto(Param: String): String;`r`nbegin`r`n  if IsAdminInstallMode then Result := '$dir\common\' + Param`r`n  else Result := '$dir\user\' + Param;`r`nend;`r`n"
    $at = [regex]::Match($text, '(?im)^\[Code\][ \t]*\r?\n')
    if ($at.Success) { $text = $text.Insert($at.Index + $at.Length, $fn) } else { $text = $text.TrimEnd() + "`r`n`r`n[Code]`r`n$fn" }
  }
  foreach ($c in $moved) { if ($text.ToLowerInvariant().Contains($c)) { throw "Twin-Iss: $c is left" } }
  return $text
}

function Watch-Files([string]$dir) {
  if (-not $dir -or -not (Test-Path -LiteralPath $dir)) { return "F $dir absent" }
  return @(Get-ChildItem -LiteralPath $dir -Recurse -Force -ErrorAction SilentlyContinue | ForEach-Object {
    if ($_.PSIsContainer) { "D $($_.FullName)" }
    else {
      $sum = if ($_.Length -le 4MB) { try { (Get-FileHash -Algorithm SHA256 -LiteralPath $_.FullName).Hash } catch { 'unreadable' } } else { '-' }
      "F $($_.FullName) $($_.Length) $($_.LastWriteTimeUtc.Ticks) $sum"
    }
  })
}

function Watch-Lines([string[]]$standIns = @(), [string[]]$Also = @()) {
  $lines = @()
  foreach ($d in @([Environment]::GetFolderPath('Programs'), [Environment]::GetFolderPath('CommonPrograms'),
                   [Environment]::GetFolderPath('DesktopDirectory'), [Environment]::GetFolderPath('CommonDesktopDirectory'),
                   (Join-Path $env:APPDATA 'Microsoft\Internet Explorer\Quick Launch\User Pinned'),
                   (Join-Path $env:APPDATA 'BattleTech'), (Join-Path $env:ProgramData 'BattleTech')) + @($Also | Where-Object { $_ })) {
    $lines += Watch-Files $d
  }
  $stand = @($standIns | Where-Object { $_ } | ForEach-Object { $_.Trim('{}').ToUpperInvariant() })
  foreach ($root in 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall', 'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall',
                    'HKCU:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall') {
    foreach ($k in Get-ChildItem $root -ErrorAction SilentlyContinue) {
      $name = $k.PSChildName
      if (@($stand | Where-Object { $name.ToUpperInvariant().Contains($_) }).Count) { continue }
      $p = Get-ItemProperty -LiteralPath $k.PSPath -ErrorAction SilentlyContinue
      $lines += "R $root\$name | $($p.DisplayName) | $($p.DisplayVersion) | $($p.InstallLocation) | $($p.UninstallString) | $($p.'Inno Setup: App Path')"
    }
  }
  return @($lines | Sort-Object)
}

function Watch-Diff([string[]]$before, [string[]]$after) {
  $d = Compare-Object @($before) @($after)
  return @($d | ForEach-Object { "$(if ($_.SideIndicator -eq '<=') { 'was' } else { 'now' }) $($_.InputObject)" })
}
