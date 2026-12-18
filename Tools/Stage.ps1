param([string]$Destination='BuildOutput/Windows')
$ErrorActionPreference='Stop'
Set-Location (Split-Path $PSScriptRoot)
$dest=(Resolve-Path -LiteralPath $Destination).Path
if (!(Test-Path "$dest/VRMLiveCasting.exe")) { throw 'Shipping archive missing' }
$sample=Join-Path $dest 'Samples/Ciesta.vrm'
if (Get-ChildItem -Recurse -Force -File -Filter *.vrm -LiteralPath $dest,Tracker/dist/LiveTracker |
    Where-Object { $_.FullName -ne $sample }) {
    throw 'Unexpected model in release'
}
New-Item -Type Directory -Force "$dest/Samples" | Out-Null
Copy-Item -LiteralPath Ciesta.vrm -Destination $sample -Force
if ((Get-FileHash -LiteralPath $sample).Hash -ne (Get-FileHash -LiteralPath Ciesta.vrm).Hash) {
    throw 'Ciesta sample copy failed verification'
}
Copy-Item -LiteralPath Docs/快速上手.txt -Destination $dest -Force
$notices=New-Item -Type Directory -Force "$dest/Notices"
$tracker=New-Item -Type Directory -Force "$dest/VRMLiveCasting/Tracker"
Copy-Item Tracker/dist/LiveTracker $tracker -Recurse -Force
Copy-Item Docs/第三方说明.md $dest -Force
Copy-Item Plugins/VRM4U/ThirdParty/assimp/LICENSE "$notices/Assimp.txt"
Copy-Item Plugins/VRM4U/ThirdParty/rapidjson/license.txt "$notices/RapidJSON.txt"
Copy-Item Docs/VRM4U-LICENSE.txt $notices
Copy-Item Tracker/libwebp-1.6.0-windows-x64/COPYING "$notices/libwebp-COPYING.txt"
Copy-Item Tracker/libwebp-1.6.0-windows-x64/PATENTS "$notices/libwebp-PATENTS.txt"
$ffmpeg='ThirdParty/FFmpeg/ffmpeg-n8.1.4-42-g989534991c-win64-lgpl-shared-8.1'
Copy-Item -LiteralPath "$ffmpeg/LICENSE.txt" -Destination "$notices/FFmpeg-LICENSE.txt"
foreach ($dll in 'avcodec-62.dll','avformat-62.dll','avutil-60.dll','swresample-6.dll','swscale-9.dll') {
    if (!(Test-Path -LiteralPath "$dest/VRMLiveCasting/Binaries/Win64/$dll")) { throw "FFmpeg runtime not staged: $dll" }
}
$pythonRoot = Tracker\.venv\Scripts\python.exe -c 'import sys;print(sys.base_prefix)'
Copy-Item "$pythonRoot/LICENSE.txt" "$notices/Python.txt"
$packages=Resolve-Path Tracker/.venv/Lib/site-packages
Get-ChildItem -Path $packages -Directory | Where-Object { $_.Name -match '(\.dist-info$|^cv2$)' } |
    ForEach-Object {
        $name=$_.Name
        Get-ChildItem $_.FullName -Recurse -File | Where-Object { $_.Name -match '^(LICENSE|NOTICE|COPYING|AUTHORS)' } |
            ForEach-Object {
                $target=New-Item -Type Directory -Force "$notices/$name"
                Copy-Item -LiteralPath $_.FullName -Destination $target -Force
            }
    }
Write-Output "Ready: $dest/VRMLiveCasting.exe"
