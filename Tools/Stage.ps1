$ErrorActionPreference='Stop'
Set-Location (Split-Path $PSScriptRoot)
$dest='BuildOutput/Windows'
if (!(Test-Path "$dest/VRMLiveCasting.exe")) { throw 'Shipping archive missing' }
if (Get-ChildItem -Recurse -File -Filter *.vrm -Path $dest,Tracker/dist/LiveTracker) {
    throw 'Unexpected model in release'
}
$notices=New-Item -Type Directory -Force "$dest/Notices"
$tracker=New-Item -Type Directory -Force "$dest/VRMLiveCasting/Tracker"
Copy-Item Tracker/dist/LiveTracker $tracker -Recurse -Force
Copy-Item Docs/使用说明.md,Docs/第三方说明.md $dest -Force
Copy-Item Plugins/VRM4U/ThirdParty/assimp/LICENSE "$notices/Assimp.txt"
Copy-Item Plugins/VRM4U/ThirdParty/rapidjson/license.txt "$notices/RapidJSON.txt"
Copy-Item Docs/VRM4U-LICENSE.txt $notices
Copy-Item Tracker/libwebp-1.6.0-windows-x64/COPYING "$notices/libwebp-COPYING.txt"
Copy-Item Tracker/libwebp-1.6.0-windows-x64/PATENTS "$notices/libwebp-PATENTS.txt"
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
