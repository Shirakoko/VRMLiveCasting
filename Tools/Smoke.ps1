param([string]$Model = 'Ciesta.vrm',[string]$Video='',[ValidateRange(960,3840)][int]$Width=1440,
    [ValidateRange(540,2160)][int]$Height=900,[switch]$WindowCapture,[ValidateRange(0,30)][int]$StressMinutes=0,
    [string]$Package='BuildOutput/Windows',[switch]$DisplayCapture,[switch]$Isolate)
$ErrorActionPreference='Stop'
Set-Location (Split-Path $PSScriptRoot)
$avatar=(Resolve-Path -LiteralPath $Model).Path
$reportDir=Join-Path $env:LOCALAPPDATA 'VRMLiveCasting\Saved'
$started=Get-Date
$cmdArgs=@('-unattended','-NoSound','-NoSplash','-RenderOffscreen','-windowed',"-ResX=$Width","-ResY=$Height",'-StudioTest',"-Avatar=$avatar")
if ($Isolate) {
    $userDir=Join-Path $PWD ("Saved/WorkspaceSmoke/"+[guid]::NewGuid().ToString('N'))
    $reportDir=Join-Path $userDir 'Saved'
    New-Item -Path $reportDir -ItemType Directory -Force | Out-Null
    $cmdArgs+="-UserDir=$userDir"
}
if ($DisplayCapture) { $cmdArgs+='-StudioTestDisplayCapture' }
if ($Video) {
    $clip=(Resolve-Path -LiteralPath $Video).Path
    $cmdArgs+="-TestVideo=$clip"
}
$fixture=$null
try {
    if ($WindowCapture -or $DisplayCapture -or $StressMinutes) {
        $token=[guid]::NewGuid().ToString('N')
        $fixtureArgs=@('-NoProfile','-STA','-File',('"{0}"' -f (Join-Path $PSScriptRoot 'WindowCaptureFixture.ps1')),'-Token',$token)
        if ($StressMinutes) { $fixtureArgs+='-Large' }
        $fixture=Start-Process -FilePath (Join-Path $PSHOME 'pwsh.exe') -ArgumentList $fixtureArgs -WindowStyle Hidden -PassThru
        $cmdArgs+="-StudioWindowToken=$token"
        if ($StressMinutes) { $cmdArgs+="-StudioStressSeconds=$($StressMinutes*60)" }
    }
    & (Join-Path $Package 'VRMLiveCasting.exe') @cmdArgs | Out-Null
    $appExitCode = $LASTEXITCODE
} finally {
    if ($fixture -and !$fixture.HasExited) { Stop-Process -InputObject $fixture }
}
foreach ($name in 'Studio-3','Studio-6','Studio-9','Studio-reload','Studio-workspace') {
    $file=Get-Item -LiteralPath (Join-Path $reportDir "$name.txt")
    if ($file.LastWriteTime -lt $started) { throw "Outdated report $name" }
    $result=Get-Content -LiteralPath $file.FullName -First 1
    Write-Output $result
    if ($name -eq 'Studio-workspace') {
        $results=Get-Content -LiteralPath $file.FullName
        $results | Select-Object -Skip 1 | Write-Output
        if ($result -ne 'passed=1' -or $results.Count -lt 14) { throw 'Workspace smoke failed' }
    } elseif ($name -eq 'Studio-reload') {
        if ($result -ne 'preserved=1 reloaded=1') { throw 'Model recovery failed' }
    } elseif ($result -notmatch 'model=1 bindings=[1-9].*output=1') { throw 'Avatar or OBS output failed' }
}
if ($appExitCode) { throw "Shipping test failed: $appExitCode" }
Write-Output "Inspect Studio-3.png, Studio-6-UI.png and Studio-Layers-UI.png in $reportDir"
