param([switch]$PromptKey)

$ErrorActionPreference = 'Stop'
$credentialDir = Join-Path $env:LOCALAPPDATA 'CarProject'
$credentialFile = Join-Path $credentialDir 'GuideBailianKey.xml'
$previousKey = $env:DASHSCOPE_API_KEY

if ($PromptKey) {
    $key = Read-Host 'Beijing Model Studio API Key' -AsSecureString
    if ($key.Length -lt 25) { throw 'The API key is too short.' }
    New-Item -ItemType Directory -Path $credentialDir -Force | Out-Null
    $key | Export-Clixml -LiteralPath $credentialFile
}

try {
    if (($PromptKey -or -not $previousKey) -and (Test-Path -LiteralPath $credentialFile)) {
        $key = Import-Clixml -LiteralPath $credentialFile
        $env:DASHSCOPE_API_KEY = [System.Net.NetworkCredential]::new('', $key).Password
    }
    & python -X utf8 -u (Join-Path $PSScriptRoot 'CarGuideGateway.py')
    exit $LASTEXITCODE
} finally {
    $env:DASHSCOPE_API_KEY = $previousKey
}
