param([string]$Engine = 'C:\Program Files\Epic Games\UE_5.5\Engine')
$ErrorActionPreference='Stop'
Set-Location (Split-Path $PSScriptRoot)
if (!(Test-Path Tracker/dist/LiveTracker/LiveTracker.exe)) { throw 'Run Tools/Setup.ps1 first' }
if (!(Test-Path Tracker/libwebp-1.6.0-windows-x64/lib/libwebp.lib)) { throw 'Run Tools/SetupWebP.ps1 first' }
# UE 5.5's Git working-set parser cannot read escaped non-ASCII paths.
$env:GIT_CONFIG_PARAMETERS=($env:GIT_CONFIG_PARAMETERS + " 'core.quotepath=false'").Trim()
& "$Engine\Build\BatchFiles\Build.bat" VRMLiveCastingEditor Win64 Development "-Project=$PWD\VRMLiveCasting.uproject" -NoUBA -NoXGE -WaitMutex -NoHotReload -MaxParallelActions=12
if ($LASTEXITCODE) { throw 'Editor build failed' }
& "$Engine\Build\BatchFiles\Build.bat" VRMLiveCasting Win64 Shipping "-Project=$PWD\VRMLiveCasting.uproject" -NoUBA -NoXGE -WaitMutex -NoHotReload -MaxParallelActions=12
if ($LASTEXITCODE) { throw 'Shipping build failed' }
& "$Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun "-project=$PWD\VRMLiveCasting.uproject" -nop4 -platform=Win64 -clientconfig=Shipping -skipbuild -cook -stage -pak -archive "-archivedirectory=$PWD\BuildOutput" -prereqs -unattended -utf8output -nodebuginfo -nocompileeditor -map=/Engine/Maps/Entry+/VRM4U/VrmAssetListObjectBPUE5 -AdditionalCookerOptions="-ddc=NoShared"
if ($LASTEXITCODE) { throw 'Packaging failed' }
& "$PSScriptRoot\Stage.ps1"
