@{ Name = 'MechWarrior 1 Rebuild'; Key = 'mw1r'; Exe = 'mw1r.exe'; AppId = '56BFB0C4-541E-42DD-909E-874C8EDA0D47'; Iss = 'tools/package/installer.iss'; Before = 'mw1r-v1.1.2'; BeforeBare = 'mw1r-v1.0.2'
   # stopped_setup_cases.ps1 (chr.psd1 says what each is)
   Defines = @('/DAppTitle=MechWarrior 1 Rebuild stand-in', '/DRootRecordName=battletech-root-stand-in.txt')  # its .iss takes all three stand-ins or none
   Define = 'AppGuid'; User = 'BattleTech\MechWarrior 1 Rebuild'; Quiet = '--help'; Links = $true; Own = @('data'); Emptied = $true
   Dropped = @('data\setup\SairaCondensed-Bold.ttf', 'data\setup\SairaCondensed-OFL.txt', 'mechwarrior.exe', 'mt32emu-2.dll', 'nukedopl.dll',
               'concrt140.dll', 'msvcp140_1.dll', 'msvcp140_2.dll', 'msvcp140_atomic_wait.dll', 'msvcp140_codecvt_ids.dll', 'vccorlib140.dll',
               'vcruntime140_threads.dll', 'licenses\Munt-COPYING.LESSER.txt', 'licenses\Nuked-LICENSE') }
