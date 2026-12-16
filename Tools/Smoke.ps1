param([string]$Model = 'Ciesta.vrm',[string]$Video='')
$ErrorActionPreference='Stop'
Set-Location (Split-Path $PSScriptRoot)
$avatar=(Resolve-Path -LiteralPath $Model).Path
$reportDir=Join-Path $env:LOCALAPPDATA 'VRMLiveCasting\Saved'
$started=Get-Date
$cmdArgs=@('-unattended','-NoSound','-NoSplash','-RenderOffscreen','-windowed','-ResX=1440','-ResY=900','-StudioTest',"-Avatar=$avatar")
if ($Video) {
    $clip=(Resolve-Path -LiteralPath $Video).Path
    $cmdArgs+="-TestVideo=$clip"
}
& .\BuildOutput\Windows\VRMLiveCasting.exe @cmdArgs | Out-Null
if ($LASTEXITCODE) { throw 'Shipping test failed' }
foreach ($name in 'Studio-3','Studio-6','Studio-9','Studio-reload') {
    $file=Get-Item -LiteralPath (Join-Path $reportDir "$name.txt")
    if ($file.LastWriteTime -lt $started) { throw "Outdated report $name" }
    $result=Get-Content -LiteralPath $file.FullName -First 1
    Write-Output $result
    if ($name -eq 'Studio-reload') {
        if ($result -ne 'preserved=1 reloaded=1') { throw 'Model recovery failed' }
    } elseif ($result -notmatch 'model=1 bindings=[1-9].*output=1') { throw 'Avatar or OBS output failed' }
}
Write-Output "Inspect Studio-3.png (forced blink and mouth), Studio-6-UI.png and Studio-9.png in $reportDir"
