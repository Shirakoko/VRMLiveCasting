$ErrorActionPreference = 'Stop'
Set-Location (Split-Path $PSScriptRoot)
function Fetch($Path, $Url, $Hash) {
    if (!(Test-Path -LiteralPath $Path)) {
        curl.exe -fLsS --retry 3 -o $Path $Url
        if ($LASTEXITCODE) { throw "Failed to fetch $Url" }
    }
    if ((Get-FileHash $Path).Hash -ne $Hash) { throw "Unexpected SHA256: $Path" }
}
Fetch Tracker/VRM4U.zip https://github.com/ruyo/VRM4U/releases/download/v1.2026.12.11/VRM4U_5_5_20261211.zip D46AC131A4D7D791718DA4B89871F8002CE48CAE2C423E4D1BEFA9ED133F23BB
if (!(Test-Path Plugins/VRM4U)) {
    tar -xf Tracker/VRM4U.zip
    if ($LASTEXITCODE) { throw 'Plugin extraction failed' }
}
Fetch Tracker/face_landmarker.task https://storage.googleapis.com/mediapipe-models/face_landmarker/face_landmarker/float16/1/face_landmarker.task 64184E229B263107BC2B804C6625DB1341FF2BB731874B0BCC2FE6544E0BC9FF
Fetch Tracker/pose_landmarker_lite.task https://storage.googleapis.com/mediapipe-models/pose_landmarker/pose_landmarker_lite/float16/1/pose_landmarker_lite.task 59929E1D1EE95287735DDD833B19CF4AC46D29BC7AFDDBBF6753C459690D574A
& "$PSScriptRoot\SetupWebP.ps1"
& "$PSScriptRoot\SetupFFmpeg.ps1"
if (!(Test-Path Tracker/.venv/Scripts/python.exe)) {
    py -3.12 -m venv Tracker/.venv
    if ($LASTEXITCODE) { throw 'Requires CPython 3.12 x64' }
}
Tracker\.venv\Scripts\python.exe -m pip install -r Tracker/requirements.txt
if ($LASTEXITCODE) { throw 'Tracker dependencies failed' }
Tracker\.venv\Scripts\python.exe -m PyInstaller --noconfirm --onedir --console --name LiveTracker --distpath Tracker/dist --workpath Tracker/build --specpath Tracker --add-data "face_landmarker.task;." --add-data "pose_landmarker_lite.task;." --exclude-module jax --exclude-module jaxlib --exclude-module tkinter --exclude-module IPython --exclude-module pytest --exclude-module scipy --log-level WARN Tracker/tracker.py
if ($LASTEXITCODE) { throw 'Tracker packaging failed' }
Tracker\.venv\Scripts\python.exe Tracker/test_tracker.py
if ($LASTEXITCODE) { throw 'Tracker tests failed' }
