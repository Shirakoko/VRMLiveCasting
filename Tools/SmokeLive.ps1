param(
    [string]$Package='BuildOutput/Live05/Windows',
    [ValidateSet(720,1080)][int]$Height=1080,
    [ValidateSet(30,60)][int]$Fps=30,
    [ValidateRange(4,1800)][int]$Seconds=6,
    [ValidateRange(960,3840)][int]$Width=1440,
    [ValidateRange(540,2160)][int]$WindowHeight=900,
    [switch]$Software,[switch]$Reconnect,[switch]$ApplicationAudio,
    [switch]$RejectUntrustedTls
)
$ErrorActionPreference='Stop'
Set-Location (Split-Path $PSScriptRoot)
$app=(Resolve-Path -LiteralPath (Join-Path $Package 'VRMLiveCasting.exe')).Path
$sample=(Resolve-Path -LiteralPath (Join-Path $Package 'Samples/Ciesta.vrm')).Path
$sdk='ThirdParty/FFmpeg/ffmpeg-n8.1.4-42-g989534991c-win64-lgpl-shared-8.1/bin'
$ffmpeg=(Resolve-Path "$sdk/ffmpeg.exe").Path
$ffprobe=(Resolve-Path "$sdk/ffprobe.exe").Path
$output=Join-Path $PWD ("Saved/LiveSmoke/"+[guid]::NewGuid().ToString('N'))
New-Item -Path $output -ItemType Directory -Force | Out-Null
$userDir=Join-Path $output 'User'
$saved=Join-Path $userDir 'Saved'
New-Item -Path $saved -ItemType Directory -Force | Out-Null
$sentinel=Join-Path $saved 'Studio-stream-live.txt'
$result=Join-Path $saved 'Studio-stream.txt'
$probeListener=[Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,0)
try { $probeListener.Start(); $port=$probeListener.LocalEndpoint.Port } finally { $probeListener.Stop() }
$raw=Join-Path $output 'received.mkv'
if ($RejectUntrustedTls -and ($Reconnect -or $ApplicationAudio)) { throw 'Run the TLS rejection test separately' }
function Start-Receiver([string]$File) {
    $recvArgs=@('-hide_banner','-nostdin','-y','-listen','1','-timeout','15','-i',"rtmp://127.0.0.1:$port/live/fixture",'-map','0','-c','copy',('"{0}"' -f $File))
    $params=@{FilePath=$ffmpeg; ArgumentList=$recvArgs; WindowStyle='Hidden'; PassThru=$true;
              RedirectStandardError="$File.log"; RedirectStandardOutput="$File.stdout"}
    $proc=Start-Process @params
    $ready=[Diagnostics.Stopwatch]::StartNew()
    while ($ready.Elapsed.TotalSeconds -lt 5 -and !$proc.HasExited) {
        if (Get-NetTCPConnection -LocalPort $port -State Listen -ErrorAction SilentlyContinue |
            Where-Object OwningProcess -eq $proc.Id) { return $proc }
        Start-Sleep -Milliseconds 100
    }
    if (!$proc.HasExited) { Stop-Process -InputObject $proc -ErrorAction SilentlyContinue }
    throw "Local RTMP receiver did not bind; see $File.log"
}

$receiver=$null
$studio=$null
$fixture=@()
$started=[datetime]::UtcNow
try {
    if ($RejectUntrustedTls) {
        $tlsLog=Join-Path $output 'tls.txt'
        $params=@{FilePath=(Join-Path $PSHOME 'pwsh.exe'); ArgumentList=@('-NoProfile','-File',
            ('"{0}"' -f (Join-Path $PSScriptRoot 'LiveTlsFixture.ps1')),'-Port',$port);
            WindowStyle='Hidden'; PassThru=$true; RedirectStandardOutput=$tlsLog; RedirectStandardError="$tlsLog.err"}
        $receiver=Start-Process @params
        $ready=[Diagnostics.Stopwatch]::StartNew()
        do {
            if ($receiver.HasExited -or $ready.Elapsed.TotalSeconds -gt 8) { throw "TLS fixture failed to listen: $tlsLog.err" }
            Start-Sleep -Milliseconds 100
        } until (Get-NetTCPConnection -LocalPort $port -State Listen -ErrorAction SilentlyContinue |
            Where-Object OwningProcess -eq $receiver.Id)
    } else { $receiver=Start-Receiver $raw }
    $argsList=@('-unattended','-NoSound','-NoSplash','-RenderOffscreen','-windowed',"-ResX=$Width","-ResY=$WindowHeight",
        '-StudioTestStream',"-StudioTestStreamPort=$port","-StudioTestStreamHeight=$Height","-StudioTestStreamFps=$Fps",
        ('-UserDir="{0}"' -f $userDir),
        "-StudioTestStreamSeconds=$Seconds",('-Avatar="{0}"' -f $sample))
    if ($Software) { $argsList+='-StudioTestSoftwareEncoder' }
    if ($RejectUntrustedTls) { $argsList+='-StudioTestStreamTls' }
    if ($Reconnect) { $argsList+='-StudioTestReconnect' }
    if ($ApplicationAudio) {
        $token=[guid]::NewGuid().ToString('N')
        foreach ($suffix in 'A','B') {
            $fixture+=Start-Process -FilePath (Join-Path $PSHOME 'pwsh.exe') -ArgumentList @('-NoProfile','-STA','-File',
                ('"{0}"' -f (Join-Path $PSScriptRoot 'LiveAudioFixture.ps1')),'-Token',"$token-$suffix") -WindowStyle Hidden -PassThru
        }
        $argsList+="-StudioTestAudioToken=$token"
    }
    $studio=Start-Process -FilePath $app -ArgumentList $argsList -WindowStyle Hidden -PassThru
    $watch=[Diagnostics.Stopwatch]::StartNew()
    $restored=$false
    $nextSample=12.0
    $shippingId=$null
    $memory=[Collections.Generic.List[long]]::new()
    while (!$studio.HasExited -and $watch.Elapsed.TotalSeconds -lt ($Seconds+55)) {
        if ($Reconnect -and !$restored -and (Test-Path -LiteralPath $sentinel) -and
            (Get-Item -LiteralPath $sentinel).LastWriteTimeUtc -ge $started) {
            Start-Sleep -Seconds 2
            if (!$receiver.HasExited) { Stop-Process -InputObject $receiver }
            $receiver.WaitForExit(3000) | Out-Null
            $raw=Join-Path $output 'reconnected.mkv'
            $receiver=Start-Receiver $raw
            $restored=$true
        }
        if ($Seconds -ge 30 -and $watch.Elapsed.TotalSeconds -ge $nextSample) {
            $nextSample+=5
            if (!$shippingId) {
                $shippingId=(Get-CimInstance Win32_Process -Filter "ParentProcessId=$($studio.Id) AND Name='VRMLiveCasting-Win64-Shipping.exe'").ProcessId
            }
            if ($shippingId -and ($child=Get-Process -Id $shippingId -ErrorAction SilentlyContinue)) {
                $memory.Add($child.PrivateMemorySize64)
            }
        }
        Start-Sleep -Milliseconds 150
    }
    if (!$studio.HasExited) { throw 'Streaming smoke timed out' }
    if (!(Test-Path -LiteralPath $result) -or (Get-Item -LiteralPath $result).LastWriteTimeUtc -lt $started) {
        throw "No fresh streaming report (exit $($studio.ExitCode)); receiver log: $raw.log"
    }
    $status=Get-Content -LiteralPath $result -Raw
    if ($RejectUntrustedTls) {
        if (!$receiver.WaitForExit(8000) -or $receiver.ExitCode -ne 0 -or
            (Get-Content -LiteralPath $tlsLog -Raw) -notmatch 'rejected' -or $status -notmatch '^passed=0') {
            throw "The untrusted TLS certificate was not rejected by both endpoints. $status"
        }
        "Passed: untrusted RTMPS certificate rejected before RTMP data ($tlsLog)"
        return
    }
    if ($studio.ExitCode -ne 0 -or $status -notmatch '^passed=1') { throw "$status (exit $($studio.ExitCode)); receiver log: $raw.log" }
    if (!$receiver.WaitForExit(8000)) { throw 'RTMP receiver did not close after stopping' }
    $data=& $ffprobe -v error -count_packets -show_entries stream=codec_name,codec_type,width,height,r_frame_rate,sample_rate,channels,nb_read_packets,start_time:stream_tags=DURATION:format=duration -of json $raw |
        Out-String | ConvertFrom-Json
    if ($LASTEXITCODE) { throw "Could not decode received FLV stream: $raw" }
    $video=$data.streams | Where-Object codec_type -eq video
    $audio=$data.streams | Where-Object codec_type -eq audio
    $expectedWidth=if ($Height -eq 720) {1280} else {1920}
    if ($video.codec_name -ne 'h264' -or $video.height -ne $Height -or $video.width -ne $expectedWidth -or
        $video.r_frame_rate -ne "$Fps/1" -or [int]$video.nb_read_packets -lt $Fps) { throw "Unexpected video: $($video | ConvertTo-Json -Compress)" }
    if ($audio.codec_name -ne 'aac' -or $audio.sample_rate -ne '48000' -or $audio.channels -ne 2 -or [int]$audio.nb_read_packets -lt 30) {
        throw "Unexpected audio: $($audio | ConvertTo-Json -Compress)"
    }
    $startSkew=[math]::Abs([double]$video.start_time-[double]$audio.start_time)
    $videoEnd=[timespan]::Parse($video.tags.DURATION.Substring(0,16),[Globalization.CultureInfo]::InvariantCulture)
    $audioEnd=[timespan]::Parse($audio.tags.DURATION.Substring(0,16),[Globalization.CultureInfo]::InvariantCulture)
    $endSkew=[math]::Abs(($videoEnd-$audioEnd).TotalSeconds)
    if ([math]::Max($startSkew,$endSkew) -gt .100) {
        throw ('Received packet skew exceeded 100 ms (start {0:F0} ms, end {1:F0} ms): {2}' -f ($startSkew*1000),($endSkew*1000),$raw)
    }
    if ($ApplicationAudio) {
        if ($status -notmatch 'app_sources=2') { throw 'Did not mix both application audio sources' }
        $levels=& $ffmpeg -hide_banner -nostdin -i $raw -map '0:a:0' -af volumedetect -f null NUL 2>&1 |
            ForEach-Object ToString | Select-String 'max_volume: (-?[\d.]+) dB'
        if (!$levels -or [double]$levels.Matches[0].Groups[1].Value -lt -55) {
            throw 'Received AAC did not contain the captured test audio'
        }
    }
    if ($Seconds -ge 30) {
        if ($memory.Count -lt 3) { throw 'Could not sample shipping process private memory' }
        $measured=$memory | Measure-Object -Minimum -Maximum
        $baseline=($memory | Select-Object -First 2 | Measure-Object -Average).Average
        $tail=($memory | Select-Object -Last 2 | Measure-Object -Average).Average
        $growth=($tail-$baseline)/1MB
        "Private memory: net {0:N1} MiB, range {1:N1} MiB; samples {2}" -f $growth,
            (($measured.Maximum-$measured.Minimum)/1MB),(($memory | ForEach-Object { [math]::Round($_/1MB) }) -join ', ')
        if ($growth -gt 96) { throw 'Private memory grew by more than 96 MiB after warm-up' }
    }
    $status.Trim()
    "{0}x{1} @ {2}, H.264 / AAC 48 kHz, packet skew start={3:F0}ms end={4:F0}ms, receiver capture: {5}" -f
        $video.width,$video.height,$Fps,($startSkew*1000),($endSkew*1000),$raw
} finally {
    if ($studio -and !$studio.HasExited) { Stop-Process -InputObject $studio -ErrorAction SilentlyContinue }
    if ($receiver -and !$receiver.HasExited) { Stop-Process -InputObject $receiver -ErrorAction SilentlyContinue }
    foreach ($p in $fixture) { if (!$p.HasExited) { Stop-Process -InputObject $p -ErrorAction SilentlyContinue } }
}
