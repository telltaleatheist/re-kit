@{ Name = 'MechWarrior 1 Remake'; Key = 'mw1'; Exe = 'mw1.exe'; AppId = 'C33F5AC5-1EFA-4952-81EA-A76A9A48AF28'; Iss = 'mw1/tools/package/installer.iss'
   # stopped_setup_cases.ps1 (chr.psd1 says what each is)
   Define = 'Mw1AppId'; User = 'BattleTech\MechWarrior 1 Remake'; Quiet = '--version'; Links = $true; Own = @('assets', 'mw1data')
   NoFolderCheck = $true  # its Setup takes any folder: no early mark
   Dropped = @('licenses\SDL3-3.4.12\LICENSE.txt', 'assets\launcher\plate.png', 'mw1data\music\combat-7101.ogg', 'mw1data\music\combat-7102.ogg',
               'mw1data\music\combat-7106.ogg', 'mw1data\music\menu-theme.ogg') }
