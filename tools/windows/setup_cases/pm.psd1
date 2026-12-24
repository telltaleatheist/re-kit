@{ Name = "Pirate's Moon Rebuild"; Key = 'pm'; Exe = 'mw3pm.exe'; AppId = '797310CA-3FB8-4FBB-8D21-47E588714765'; Iss = 'tools/windows/installer.iss'
   # stopped_setup_cases.ps1 (chr.psd1 says what each is)
   Define = 'PmAppId'; User = "BattleTech\Pirate's Moon"; Quiet = '--version'; Links = $true; Own = @('assets')
   Dropped = @('licenses\SDL3-3.4.12\LICENSE.txt')
   # normal_user.ps1 (its head says what each is); mw3.psd1 says why its start ends at its window
   Normal = @{ Setup = @('--setup', '--install', '{copy}'); Env = @{ MW3_USUAL_FOLDER = '{user}' }
               Start = @('--hidden', '--nosound', '--no-import', '--no-launcher', '-nofmv', '--frames', '60'); StartEnv = @{ SDL_VIDEO_DRIVER = '' }
               Reaches = 'reads its files, up to opening its window'; Ends = 1
               Log = '{user}\mw3.log'; Said = 'SDL GPU direct3d12'; Writable = @('install', 'video', 'music') } }
