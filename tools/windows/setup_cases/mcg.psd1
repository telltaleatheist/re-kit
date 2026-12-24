@{ Name = 'MechCommander Gold Rebuild'; Key = 'mcg'; Exe = 'mcg.exe'; AppId = '1E7506F5-407B-4D1C-BB84-5DD7E52AB2EB'; Iss = 'tools/package/installer.iss'
   # stopped_setup_cases.ps1 (chr.psd1 says what each is)
   Defines = @('/DAppTitle=MechCommander Gold Rebuild stand-in', '/DRootRecordName=battletech-root-stand-in.txt')  # its .iss takes all three stand-ins or none
   Define = 'AppGuid'; User = 'BattleTech\MechCommander Gold Rebuild'; Quiet = '--version'; Links = $true; Own = @('licenses', 'data'); Emptied = $true }
