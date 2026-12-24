@{ Name = 'Revenge Rebuild'; Key = 'chr'; Exe = 'chr.exe'; AppId = '332207BE-F98B-4055-A1AF-5DCD78F47FEB'; Iss = 'tools/package/installer.iss'; Before = 'chr-v1.0.3'
   # stopped_setup_cases.ps1: the .iss's AppId define, the user folder, the quiet option (it opens nothing and writes
   # nothing), the package's own folders beside licenses\ (the first gets the planted player's file). Emptied: the Setup
   # before BT-217 emptied that folder. AllUsers: stopped for all users too. Dropped: files it removes by name.
   # Links: its uninstaller leaves an install folder that is a link.
   Define = 'AppGuid'; User = 'BattleTech\Revenge Rebuild'; Quiet = '--version'; Links = $true; Own = @('data'); Emptied = $true; AllUsers = $true
   # normal_user.ps1 (its head says what each is)
   Normal = @{ Setup = @('--setup', '--install', '{copy}'); Start = @(); Env = @{ REVENGE_SAVE_DIRECTORY = '{user}' }
               StartEnv = @{ REVENGE_HARNESS_SCRIPT = '{work}\first.keys'; REVENGE_HARNESS_OUT = '{work}\harness' }
               Files = @{ 'first.keys' = "@snap:first_wait`n"; 'harness\about.txt' = "the start's proof`n" }; Proof = '{work}\harness\done.txt' } }
