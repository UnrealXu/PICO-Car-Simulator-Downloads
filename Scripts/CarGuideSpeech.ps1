param([Parameter(Mandatory)][ValidateSet('speak','transcribe')][string]$Mode)

$ErrorActionPreference = 'Stop'
$utf8 = [System.Text.UTF8Encoding]::new($false)
[Console]::InputEncoding = $utf8
[Console]::OutputEncoding = $utf8
Add-Type -AssemblyName System.Speech
$mandarin = [Globalization.CultureInfo]::GetCultureInfo('zh-CN')
$inputText = [Console]::In.ReadToEnd()

if ($Mode -eq 'speak') {
    $speech = [System.Speech.Synthesis.SpeechSynthesizer]::new()
    $wave = [System.IO.MemoryStream]::new()
    try {
        $speech.SelectVoiceByHints([System.Speech.Synthesis.VoiceGender]::NotSet,
            [System.Speech.Synthesis.VoiceAge]::NotSet, 0, $mandarin)
        $format = [System.Speech.AudioFormat.SpeechAudioFormatInfo]::new(16000,
            [System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen,
            [System.Speech.AudioFormat.AudioChannel]::Mono)
        $speech.SetOutputToAudioStream($wave, $format)
        $speech.Speak($inputText)
        $speech.SetOutputToNull()
        [Console]::Out.Write([Convert]::ToBase64String($wave.ToArray()))
    } finally {
        $speech.Dispose()
        $wave.Dispose()
    }
    exit
}

$engine = [System.Speech.Recognition.SpeechRecognitionEngine]::new($mandarin)
$audio = [System.IO.MemoryStream]::new([Convert]::FromBase64String($inputText))
try {
    $engine.LoadGrammar([System.Speech.Recognition.DictationGrammar]::new())
    $engine.SetInputToWaveStream($audio)
    $line = $engine.Recognize([TimeSpan]::FromSeconds(7))
    if ($null -ne $line) {
        [Console]::Out.Write($line.Text)
    }
} finally {
    $engine.Dispose()
    $audio.Dispose()
}
