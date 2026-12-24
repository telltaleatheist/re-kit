@{ Name = 'MechWarrior 3'; Key = 'mw3'; Exe = 'mw3.exe'; AppId = '8C7000EA-0732-4C93-ACD2-A39F84FC8CCD'; Iss = 'tools/windows/installer.iss'
   # stopped_setup_cases.ps1 (chr.psd1 says what each is)
   Define = 'AloneAppId'; Defines = @('/DStem=Mech3', '/DSharedAppId=B7E5F217-1A2B-4C3D-8E4F-5A6B7C8D9E10')
   User = 'BattleTech\MechWarrior 3'; Quiet = '--version'; Links = $true; Own = @('assets')
   Dropped = @('licenses\SDL3-3.4.12\LICENSE.txt', 'assets\launcher\plate.png')
   # Games whose files may be in its folder (the shared cases): the .iss's AppId define, and what an earlier package of ours had.
   Known = 'tools/package/known-files.txt'
   Others = @(@{ Key = 'pm'; Define = 'PmAppId'; User = "BattleTech\Pirate's Moon"; Files = @('mw3pm.exe') },
              @{ Key = 'mw1'; Define = 'Mw1AppId'; User = 'BattleTech\MechWarrior 1 Remake'; Files = @('mw1.exe', 'mw1data\mw1hub.zrd', 'README-MW1.txt', 'THIRD-PARTY-MW1.txt') }) }
