$ErrorActionPreference = 'Stop'
Set-Location (Split-Path $PSScriptRoot)
$tag = 'autobuild-2026-12-17-12-44'
$name = 'ffmpeg-n8.1.4-42-g989534991c-win64-lgpl-shared-8.1'
$hash = '330D6BB675635C53B0299469906856AA063EE1FC353B285898003F571EE6D2DB'
$root = Join-Path $PWD 'ThirdParty/FFmpeg'
New-Item -ItemType Directory -Path $root -Force | Out-Null
$zip = Join-Path $root "$name.zip"
if (!(Test-Path -LiteralPath $zip)) {
    curl.exe -fLsS --retry 3 -o $zip "https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/$tag/$name.zip"
    if ($LASTEXITCODE) { throw 'FFmpeg download failed' }
}
if ((Get-FileHash -LiteralPath $zip).Hash -ne $hash) { throw "Unexpected FFmpeg SHA256: $zip" }
tar.exe -xf $zip -C $root
if ($LASTEXITCODE) { throw 'FFmpeg extraction failed' }
if (!(Test-Path -LiteralPath "$root/$name/lib/avcodec.lib")) { throw 'FFmpeg MSVC import libraries missing' }
