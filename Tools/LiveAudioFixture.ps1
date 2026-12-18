param([Parameter(Mandatory)][ValidatePattern('^[0-9a-f]{32}-[AB]$')][string]$Token)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Windows.Forms
$form=[Windows.Forms.Form]::new()
$form.Text="VLC-Audio-$Token"
$form.Width=270
$form.Height=80
$form.ShowInTaskbar=$false
$pcm=[IO.MemoryStream]::new()
$writer=[IO.BinaryWriter]::new($pcm)
$sampleRate=48000
$count=$sampleRate
$pitch=if ($Token.EndsWith('-A')) {440} else {660}
try {
    $writer.Write([Text.Encoding]::ASCII.GetBytes('RIFF'))
    $writer.Write([int](36+$count*2))
    $writer.Write([Text.Encoding]::ASCII.GetBytes('WAVEfmt '))
    $writer.Write([int]16)
    $writer.Write([int16]1)
    $writer.Write([int16]1)
    $writer.Write([int]$sampleRate)
    $writer.Write([int]($sampleRate*2))
    $writer.Write([int16]2)
    $writer.Write([int16]16)
    $writer.Write([Text.Encoding]::ASCII.GetBytes('data'))
    $writer.Write([int]($count*2))
    for ($i=0; $i -lt $count; ++$i) {
        $writer.Write([int16](950*[Math]::Sin(2*[Math]::PI*$pitch*$i/$sampleRate)))
    }
    $pcm.Position=0
    $sound=[System.Media.SoundPlayer]::new($pcm)
    try {
        $sound.Load()
        $sound.PlayLooping()
        [Windows.Forms.Application]::Run($form)
    } finally { $sound.Stop(); $sound.Dispose() }
} finally { $form.Dispose(); $writer.Dispose(); $pcm.Dispose() }
