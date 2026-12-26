# Checks a launcher's package folder (package.cmd, in the family's repo): every DLL that its programs and DLLs import is
# in the folder or part of Windows (System32, or an api-ms-win-* set), the Visual C++ runtime counting as missing unless it
# is in the folder (a player may not have it); what is linked into the program has its licenses there; and no local path or
# user name is in any file. What else must not be there: parts.py, nothing-else.
# Needs dumpbin (vcvars64). Usage: check_dist.ps1 <folder> -Program <name> -Known <list>
# -Known ("<sum>  <name>" lines, written by tools/window/chromium.py and nothing else): a file with one of those sums is
# Chromium's own; its text is searched for the user's name alone. Nothing is let through by its name or its folder.
param([Parameter(Mandatory = $true)][string]$Dist, [Parameter(Mandatory = $true)][string]$Program, [Parameter(Mandatory = $true)][string]$Known)
$ErrorActionPreference = 'Stop'
$sys = Join-Path $env:SystemRoot 'System32'
$runtime = '^(vcruntime|msvcp|concrt|vccorlib)\d'
$missing = @()
$folders = @($Dist) + @(Get-ChildItem -LiteralPath $Dist -Directory -Filter 'chromium-*' | ForEach-Object { $_.FullName })
if ($folders.Count -ne 2) { $missing += "one chromium-<version> folder: $($folders.Count - 1)" }
$chromium = @{}
Get-Content -LiteralPath $Known | Where-Object { $_ } | ForEach-Object { $chromium[($_ -split '  ', 2)[0]] = $true }
if (-not (Test-Path -LiteralPath (Join-Path $Dist 'assets\launcher\pages\index.html'))) { $missing += 'assets\launcher\pages (the screens)' }
foreach ($folder in $folders) {
  if (-not (Test-Path -LiteralPath $folder)) { continue }
  $here = Get-ChildItem -LiteralPath $folder -File | ForEach-Object { $_.Name.ToLowerInvariant() }
  foreach ($bin in Get-ChildItem -LiteralPath $folder -File | Where-Object { $_.Extension -in '.exe', '.dll' }) {
    $deps = & dumpbin /nologo /dependents $bin.FullName | Where-Object { $_ -match '^\s+(\S+\.dll)\s*$' } |
      ForEach-Object { $Matches[1].ToLowerInvariant() }
    foreach ($d in $deps) {
      if ($here -contains $d) { continue }
      if ($d -match '^(api|ext)-ms-win-') { continue }
      if ($d -notmatch $runtime -and (Test-Path -LiteralPath (Join-Path $sys $d))) { continue }
      $missing += "$($bin.Name) needs $d"
    }
  }
}
if (-not (Test-Path -LiteralPath (Join-Path $Dist "$Program.exe"))) { $missing += "$Program.exe (the program itself)" }
# The libraries linked into the program carry no file of their own: their licenses must be there.
foreach ($lib in 'libarchive-*', 'zlib-*', 'xz-*', 'rmlui', 'miniz', 'monocypher', 'freetype-*') {
  $dir = Get-ChildItem -LiteralPath (Join-Path $Dist 'licenses') -Directory -Filter $lib -ErrorAction SilentlyContinue
  if (-not $dir -or -not (Get-ChildItem -LiteralPath $dir[0].FullName -File)) { $missing += "licenses\$lib (its license)" }
}
# No local path or user name in any file: every byte, as ASCII and UTF-16 (check_paths.py on the Mac and Linux). The
# public addresses are allowed: github.com/<user>, api.github.com/repos/<user>, raw.githubusercontent.com/<user>, and the
# same on the family's own mirrors (packaging.json's "public_hosts"), a host's name included.
$hosts = @(& python -I (Join-Path $PSScriptRoot 'settings.py') get public_hosts | Where-Object { $_ })
if ($LASTEXITCODE) { exit 1 }
$words = @('/Volumes/', '/Users/', '/home/', 'C:\Users\', 'C:/Users/') +
  @($env:USERNAME, (Split-Path -Leaf $env:USERPROFILE)) | Where-Object { $_ -and $_.Length -ge 4 } | Select-Object -Unique
$rxName = [regex]((@($env:USERNAME, (Split-Path -Leaf $env:USERPROFILE)) | Where-Object { $_ -and $_.Length -ge 4 } | ForEach-Object { [regex]::Escape($_) }) -join '|')
$rx = [regex](($words | ForEach-Object { [regex]::Escape($_) }) -join '|')
$latin = [Text.Encoding]::GetEncoding(28591)
$public = @('github.com/', 'github.com/repos/', 'raw.githubusercontent.com/') + @($hosts | ForEach-Object { "$_/"; "$_/api/v1/repos/" })
function Test-Public($text, $m) {
  foreach ($p in $public) {
    if ($m.Index -ge $p.Length -and $text.Substring($m.Index - $p.Length, $p.Length) -ieq $p) { return $true }
  }
  foreach ($h in $hosts) {  # the name inside the host's own name
    $from = [Math]::Max(0, $m.Index - $h.Length)
    $at = $text.IndexOf($h, $from, [Math]::Min($text.Length - $from, 2 * $h.Length), [StringComparison]::OrdinalIgnoreCase)
    if ($at -ge 0 -and $at -le $m.Index -and $m.Index + $m.Length -le $at + $h.Length) { return $true }
  }
  return $false
}
$leaks = @()
foreach ($f in Get-ChildItem -LiteralPath $Dist -Recurse -File) {
  $bytes = [IO.File]::ReadAllBytes($f.FullName)
  $its = if ($chromium.Count -and $chromium[(Get-FileHash -Algorithm SHA256 -LiteralPath $f.FullName).Hash.ToLowerInvariant()]) { $rxName } else { $rx }
  foreach ($text in $latin.GetString($bytes), [Text.Encoding]::Unicode.GetString($bytes)) {
    $hit = $its.Matches($text) | Where-Object { -not (Test-Public $text $_) } | Select-Object -First 1
    if ($hit) { $leaks += "$($f.FullName.Substring($Dist.Length)): $($hit.Value)"; break }
  }
}
if ($leaks) { $leaks | ForEach-Object { Write-Host "local path or user name in the package: $_" } }
if ($missing.Count -gt 0) { $missing | ForEach-Object { Write-Host "missing: $_" } }
if ($missing.Count -gt 0 -or $leaks) { exit 1 }
$n = (Get-ChildItem -LiteralPath $Dist -File).Count
Write-Host "check_dist: $n files; every DLL present or Windows'; the linked-in libraries' licenses; no local path or user name"
