@{ Name = 'Inception Rebuild'; Key = 'chi'; Exe = 'chi.exe'; AppId = '11AFD380-EF35-4002-81BC-7312A6971E0F'; Iss = 'tools/package/installer.iss'; Before = 'chi-v1.1.3'
   # stopped_setup_cases.ps1 (chr.psd1 says what each is)
   Define = 'AppGuid'; User = 'BattleTech\Inception Rebuild'; Quiet = '--help'; Links = $true; Own = @('data'); Emptied = $true }
