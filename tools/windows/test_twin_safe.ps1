# twin_safe.ps1's rules for {localappdata}, on made-up .iss texts: nothing is built or installed.
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\windows\test_twin_safe.ps1 [<another twin_safe.ps1: a break>]
param([string]$Of = (Join-Path $PSScriptRoot 'twin_safe.ps1'))
$ErrorActionPreference = 'Stop'
. $Of
$dir = Join-Path ([IO.Path]::GetTempPath()) "twin-safe-$PID"; $bad = 0
$names = "#define FamilyName `"Meadow`"`n#define Program `"meadow-launcher`"`n"
$end = "`n[Icons]`nName: `"{autoprograms}\x`"`n[Code]`n"
function Try-It([string]$name, [string]$refused, [string]$path, [string]$defs = $names, [string]$to = $dir, [switch]$OneMode, [string[]]$Families = @()) {
  $said = ''; $out = ''
  try { $out = Twin-Iss ($defs + $end + "Dir := ExpandConstant('$path');`n") $to -ByMode:(-not $OneMode) -Families $Families } catch { $said = "$_" }
  $ok = if ($refused) { $said -like "*$refused*" } else { -not $said -and $out.Contains("$to\localappdata\") -and $out -notmatch '\{localappdata\}' }
  if (-not $ok) { $script:bad++ }
  Write-Host "$(if ($ok) { 'ok   ' } else { 'FAIL ' }) $name$(if (-not $ok) { ": $said" })"
}
$own = '{localappdata}\{#Program}'
try {
  Try-It "the launcher's own folder goes under the twin's" '' $own
  Try-It 'the same by its plain name, the family given' '' '{localappdata}\meadow-launcher\window' '' -Families 'Meadow'
  Try-It 'the bare folder' "no folder of the launcher's own" '{localappdata}'
  Try-It 'the bare folder with a slash' "no folder of the launcher's own" '{localappdata}\'
  Try-It 'every folder in it' "no folder of the launcher's own" '{LocalAppData}\*'
  Try-It 'a name glued to it' "no folder of the launcher's own" '{localappdata}x\y'
  Try-It 'a name that is not known' "no folder of the launcher's own" '{localappdata}\{#Other}'
  Try-It 'a way out of it' "no folder of the launcher's own" '{localappdata}\meadow-launcher\..\Meadow'
  Try-It "the family's folder" "a family's folder" '{localappdata}\{#Pas(FamilyName)}\games'
  Try-It "the family's folder in small letters, with a dot" "a family's folder" '{localappdata}\meadow.'
  Try-It "another family's, given" "a family's folder" '{localappdata}\Harbor' -Families 'Harbor'
  Try-It 'no family known' 'no family is known' '{localappdata}\meadow-launcher' ''
  Try-It 'a Setup of one mode' 'which a twin does not move' $own -OneMode
  foreach ($r in "$([Environment]::GetFolderPath('LocalApplicationData'))\Meadow", "$([Environment]::GetFolderPath('ApplicationData'))\Meadow", "$env:ProgramFiles\Meadow") {
    Try-It "a twin's folder in $(Split-Path (Split-Path $r) -Leaf)\..." 'is in a real folder' $own -to $r
  }
  Try-It "a twin's folder that is not whole" 'is not a whole path' $own -to 'twin'
  $none = ''; try { $null = Watch-Lines @('X') } catch { $none = "$_" }
  if ($none -like '*whose folders*') { Write-Host 'ok    nobody watched: refused' } else { $bad++; Write-Host 'FAIL  nobody watched' }
} finally { if (Test-Path -LiteralPath $dir) { Remove-Item -Recurse -Force -LiteralPath $dir } }
Write-Host "$bad failed"; exit $bad
