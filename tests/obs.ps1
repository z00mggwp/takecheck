# Records with the real OBS on Windows. The scene is empty, so a black picture has to be found.
# obs.ps1 OBS_FOLDER PLUGIN_ZIP OUTPUT_FOLDER. It changes the settings of OBS, so run it only on a computer without OBS.
param([string]$Obs, [string]$Zip, [string]$Out)
$ErrorActionPreference = 'Stop'
$config = "$env:APPDATA\obs-studio"
if (Test-Path $config) { throw "There are settings of OBS on this computer. Nothing was done." }
New-Item -ItemType Directory -Force $Out, "$config\basic\profiles\Test", "$config\basic\scenes", "$env:TEMP\takes", "$env:ProgramData\obs-studio\plugins" | Out-Null

# As the README says
Expand-Archive $Zip "$env:ProgramData\obs-studio\plugins" -Force

$settings = "[General]`nFirstRun=true`nLastVersion=553648128`nInfoIncrement=9999`nPre31Migrated=true`n[Basic]`nProfile=Test`nProfileDir=Test`nSceneCollection=Test`nSceneCollectionFile=Test`nConfigOnNewProfile=false`n"
$settings | Out-File -Encoding ascii "$config\global.ini"
$settings | Out-File -Encoding ascii "$config\user.ini"
$folder = "$env:TEMP\takes" -replace '\\', '/'
"[General]`nName=Test`n[Output]`nMode=Simple`n[SimpleOutput]`nFilePath=$folder`nRecFormat2=mkv`nRecQuality=Small`nRecEncoder=x264`n[Video]`nBaseCX=640`nBaseCY=360`nOutputCX=640`nOutputCY=360`nFPSCommon=30`n" | Out-File -Encoding ascii "$config\basic\profiles\Test\basic.ini"
'{"name":"Test","current_scene":"Scene","current_program_scene":"Scene","scene_order":[{"name":"Scene"}],"sources":[{"id":"scene","versioned_id":"scene","name":"Scene","enabled":true,"settings":{"items":[]}}]}' | Out-File -Encoding ascii "$config\basic\scenes\Test.json"

$process = Start-Process "$Obs\bin\64bit\obs64.exe" -WorkingDirectory "$Obs\bin\64bit" -PassThru -ArgumentList '--multi', '--collection', 'Test', '--profile', 'Test', '--startrecording', '--disable-shutdown-check', '--disable-updater', '--disable-missing-files-check'
$log = $null
for ($i = 0; $i -lt 60; $i++) {
    Start-Sleep 1
    $file = Get-ChildItem "$config\logs\*.txt" -ErrorAction SilentlyContinue | Select-Object -Last 1
    if ($file) { $log = Get-Content $file.FullName; if ($log -match 'picture was black') { break } }
    if ($process.HasExited) { break }
}

Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$bounds = [Windows.Forms.Screen]::PrimaryScreen.Bounds
$picture = New-Object Drawing.Bitmap $bounds.Width, $bounds.Height
[Drawing.Graphics]::FromImage($picture).CopyFromScreen($bounds.Location, [Drawing.Point]::Empty, $bounds.Size)
$picture.Save("$Out\windows.png")

if (-not $process.HasExited) { [void]$process.CloseMainWindow(); if (-not $process.WaitForExit(8000)) { $process.Kill() } }
if ($file) { Copy-Item $file.FullName "$Out\windows.log"; $log = Get-Content $file.FullName }
$log | Select-String 'takecheck|Recording|D3D|adapter|rror|Failed|crash' | Select-Object -First 40

if (-not ($log -match '\[takecheck\] loaded')) { throw 'the plugin was not loaded' }
if (-not ($log -match 'takecheck\] at .*The picture was black')) { throw 'the black picture was not noticed' }
'all passed'
