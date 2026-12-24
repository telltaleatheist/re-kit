@{ Name = 'Inception Rebuild'; Key = 'chi'; Exe = 'chi.exe'; AppId = '11AFD380-EF35-4002-81BC-7312A6971E0F'; Iss = 'tools/package/installer.iss'; Before = 'chi-v1.1.3'
   # stopped_setup_cases.ps1 (chr.psd1 says what each is)
   Define = 'AppGuid'; User = 'BattleTech\Inception Rebuild'; Quiet = '--help'; Links = $true; Own = @('data'); Emptied = $true
   # normal_user.ps1 (its head says what each is)
   Normal = @{ Setup = @('--setup', '--install', '{copy}'); Start = @('--map', '1', '--script', 'up', '--screenshot', '{work}\start.bmp')
               Env = @{ CHR_DATA_DIR = '{user}'; CHR_HIDDEN = '1'; SDL_RENDER_DRIVER = 'software' }; Proof = '{work}\start.bmp' } }
