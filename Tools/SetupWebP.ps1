$ErrorActionPreference = 'Stop'
Set-Location (Split-Path $PSScriptRoot)
$version = '1.6.0'
$name = "libwebp-$version-windows-x64"
$folder = "Tracker/$name"
$archive = "$folder.zip"
function Get-Verified($Path, $Url, $Hash) {
    if (!(Test-Path -LiteralPath $Path)) {
        curl.exe -fLsS --retry 3 -o $Path $Url
        if ($LASTEXITCODE) { throw "Download failed: $Url" }
    }
    if ((Get-FileHash -LiteralPath $Path).Hash -ne $Hash) { throw "Unexpected SHA256: $Path" }
}
Get-Verified $archive "https://storage.googleapis.com/downloads.webmproject.org/releases/webp/$name.zip" 48886F506B21F62E4661F0F4CBFCA19800897C385128E8902542D29A950C93F1
tar -xf $archive -C Tracker "$name/include" "$name/lib"
if ($LASTEXITCODE) { throw 'libwebp extraction failed' }
Get-Verified "$folder/COPYING" "https://raw.githubusercontent.com/webmproject/libwebp/v$version/COPYING" 5AEC868F669E384A22372A4E8A1A6CD7D44C64CD451F960CA69CC170D1E13ACF
Get-Verified "$folder/PATENTS" "https://raw.githubusercontent.com/webmproject/libwebp/v$version/PATENTS" CC3273E0694EA5896145E0677699B53471B03EA43021DDC50E7923FBB9F5023C
