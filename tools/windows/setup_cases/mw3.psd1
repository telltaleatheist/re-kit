@{ Name = 'MechWarrior 3'; Key = 'mw3'; Exe = 'mw3.exe'; AppId = '8C7000EA-0732-4C93-ACD2-A39F84FC8CCD'; Iss = 'tools/windows/installer.iss'
   # stopped_setup_cases.ps1 (chr.psd1 says what each is)
   Define = 'AloneAppId'; Defines = @('/DStem=Mech3', '/DSharedAppId=B7E5F217-1A2B-4C3D-8E4F-5A6B7C8D9E10')
   User = 'BattleTech\MechWarrior 3'; Quiet = '--version'; Links = $true; Own = @('assets')
   Dropped = @('licenses\SDL3-3.4.12\LICENSE.txt', 'assets\launcher\plate.png')
   # Games whose files may be in its folder (the shared cases): the .iss's AppId define, and what an earlier package of ours had.
   Known = 'tools/package/known-files.txt'
   Others = @(@{ Key = 'pm'; Define = 'PmAppId'; User = "BattleTech\Pirate's Moon"; Files = @('mw3pm.exe') },
              @{ Key = 'mw1'; Define = 'Mw1AppId'; User = 'BattleTech\MechWarrior 1 Remake'; Files = @('mw1.exe', 'mw1data\mw1hub.zrd', 'README-MW1.txt', 'THIRD-PARTY-MW1.txt') })
   # normal_user.ps1 (its head says what each is)
   Normal = @{ Setup = @('--setup', '--install', '{copy}'); Env = @{ MW3_USUAL_FOLDER = '{user}' }
               Start = @('--hidden', '--nosound', '--no-import', '--no-launcher', '-nofmv', '--frames', '60')
               StartEnv = @{ SDL_VIDEO_DRIVER = '' }  # its graphics have no window on the dummy driver; --hidden shows none
               # Windows gives a session without a screen (ssh) no swapchain: the start ends there, with 1, its files read.
               Reaches = 'reads its files, up to opening its window'; Ends = 1
               Log = '{user}\mw3.log'; Said = '(?s)data version 1\.\d.*SDL GPU direct3d12'; Writable = @('install', 'video', 'music') } }
