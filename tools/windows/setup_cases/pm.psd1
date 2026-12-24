@{ Name = "Pirate's Moon Rebuild"; Key = 'pm'; Exe = 'mw3pm.exe'; AppId = '797310CA-3FB8-4FBB-8D21-47E588714765'; Iss = 'tools/windows/installer.iss'
   # stopped_setup_cases.ps1 (chr.psd1 says what each is)
   Define = 'PmAppId'; User = "BattleTech\Pirate's Moon"; Quiet = '--version'; Links = $true; Own = @('assets')
   Dropped = @('licenses\SDL3-3.4.12\LICENSE.txt') }
