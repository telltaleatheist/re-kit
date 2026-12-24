@{ Name = 'MechWarrior 1 Remake'; Key = 'mw1'; Exe = 'mw1.exe'; AppId = 'C33F5AC5-1EFA-4952-81EA-A76A9A48AF28'; Iss = 'mw1/tools/package/installer.iss'
   # stopped_setup_cases.ps1 (chr.psd1 says what each is)
   Define = 'Mw1AppId'; User = 'BattleTech\MechWarrior 1 Remake'; Quiet = '--version'; Links = $true; Own = @('assets', 'mw1data')
   NoFolderCheck = $true  # its Setup takes any folder: no early mark
   Dropped = @('licenses\SDL3-3.4.12\LICENSE.txt', 'assets\launcher\plate.png', 'mw1data\music\combat-7101.ogg', 'mw1data\music\combat-7102.ogg',
               'mw1data\music\combat-7106.ogg', 'mw1data\music\menu-theme.ogg')
   # normal_user.ps1 (its head says what each is); mw3.psd1 says why its start ends at its window. -Needs: mw3 and pm, installed copies.
   Normal = @{ Setup = @('--write-dir', '{user}', '--setup', '--install', '{copy}'); Status = @('--write-dir', '{user}', '--status')
               Start = @('--write-dir', '{user}', '--install', '{pm}', '--mw3-install', '{mw3}', '--hidden', '--nosound', '--no-import', '-nofmv', '--frames', '60')
               Env = @{ MW3_USUAL_FOLDER = '{user}' }; StartEnv = @{ SDL_VIDEO_DRIVER = '' }
               Reaches = 'reads its files, up to opening its window'; Ends = 1; Log = '{user}\mw3.log'; Said = 'SDL GPU direct3d12' } }
