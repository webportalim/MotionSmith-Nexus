param(
    [string]$EngineRoot = "C:\Program Files\Epic Games\UE_5.8",
    [string]$PythonPath = "",
    [switch]$NoEditor
)
$ErrorActionPreference = "Stop"
$nexusProject = Join-Path $PSScriptRoot "MotionSmithNexusTest.uproject"
$nexusPluginRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "Plugins\MotionSmithNexus")).Path
$nexusStateDir = Join-Path $PSScriptRoot "Saved\MotionSmithNexus"
$nexusEndpointFile = Join-Path $nexusStateDir "bridge.json"
$nexusEditor = Join-Path $EngineRoot "Engine\Binaries\Win64\UnrealEditor.exe"
$nexusVersion = Get-Content -LiteralPath (Join-Path $EngineRoot "Engine\Build\Build.version") -Raw | ConvertFrom-Json
if ($nexusVersion.MajorVersion -ne 5 -or $nexusVersion.MinorVersion -ne 8) {
    throw "This test environment requires Unreal Engine 5.8."
}
if (-not (Test-Path -LiteralPath $nexusEditor)) { throw "Unreal Editor not found." }
if (-not (Test-Path -LiteralPath (Join-Path $PSScriptRoot "Content\Maps\NexusTest.umap"))) {
    throw "The NexusTest map has not been prepared."
}
if ($NoEditor) {
    if (-not $PythonPath) {
        $PythonPath = Join-Path $EngineRoot "Engine\Binaries\ThirdParty\Python3\Win64\python.exe"
    }
    $PythonPath = (Resolve-Path -LiteralPath $PythonPath).Path
    New-Item -ItemType Directory -Path $nexusStateDir -Force | Out-Null
    Add-Type -AssemblyName System.Net.Http
    $nexusHandler = [System.Net.Http.HttpClientHandler]::new()
    $nexusHandler.UseProxy = $false
    $nexusHandler.AllowAutoRedirect = $false
    $nexusHttp = [System.Net.Http.HttpClient]::new($nexusHandler)
    $nexusHttp.Timeout = [TimeSpan]::FromSeconds(3)
    $script:nexusBridgeHealthError = "Pairing file is not available."
    $script:nexusBridgeStartTime = 0
    function Test-NexusBridge {
        try {
            $pairing = Get-Content -LiteralPath $nexusEndpointFile -Raw | ConvertFrom-Json
            if ($pairing.protocol_version -ne 1 -or
                $pairing.url -notmatch '^http://127\.0\.0\.1:[0-9]{1,5}$' -or
                $pairing.token -cnotmatch '^[A-Za-z0-9_-]{32,128}$') { throw "Invalid bridge pairing file." }
            $nexusHttp.DefaultRequestHeaders.Authorization = [System.Net.Http.Headers.AuthenticationHeaderValue]::new("Bearer", $pairing.token)
            $script:nexusBridgeUrl = $pairing.url
            $response = $nexusHttp.GetAsync($pairing.url + "/v1/health").GetAwaiter().GetResult()
            try {
                if (-not $response.IsSuccessStatusCode) { throw "Bridge health returned HTTP $([int]$response.StatusCode)." }
                $health = $response.Content.ReadAsStringAsync().GetAwaiter().GetResult() | ConvertFrom-Json
                if ($health.protocol_version -ne 1 -or $health.name -ne "MotionSmith Nexus") { throw "Unexpected bridge service." }
                $script:nexusBridgeStartTime = $health.start_time
                return $true
            } finally { $response.Dispose() }
        } catch {
            $script:nexusBridgeHealthError = $_.Exception.GetBaseException().Message
            return $false
        }
    }
    try {
        $running = Test-NexusBridge
        $latest = Get-ChildItem -LiteralPath (Join-Path $nexusPluginRoot "Bridge") -Filter "*.py" |
            Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
        if ($running -and (-not $script:nexusBridgeStartTime -or
            $latest.LastWriteTimeUtc -gt [DateTimeOffset]::FromUnixTimeMilliseconds([int64]($script:nexusBridgeStartTime * 1000)).UtcDateTime)) {
            $body = [System.Net.Http.StringContent]::new("{}", [System.Text.Encoding]::UTF8, "application/json")
            try {
                $nexusPairing = Get-Content -LiteralPath $nexusEndpointFile -Raw | ConvertFrom-Json
                if ($nexusPairing.auth_version -eq 2) {
                    if ($nexusPairing.editor_auth -ne "local-user") { throw "This bridge is owned by an Editor. Restart it from that Editor." }
                    $nexusProjectKeyText = $PSScriptRoot.Replace('\', '/').TrimEnd('/').ToLowerInvariant()
                    $nexusMd5 = [System.Security.Cryptography.MD5]::Create()
                    try { $nexusProjectKey = [BitConverter]::ToString($nexusMd5.ComputeHash([System.Text.Encoding]::UTF8.GetBytes($nexusProjectKeyText))).Replace('-', '').ToLowerInvariant() }
                    finally { $nexusMd5.Dispose() }
                    $nexusEditorCredentialPath = Join-Path $env:LOCALAPPDATA "MotionSmithNexus\$nexusProjectKey\editor.token"
                    $nexusEditorCredential = (Get-Content -LiteralPath $nexusEditorCredentialPath -Raw).Trim()
                    $nexusSignatureText = "1|2|local-user|$($nexusPairing.url)|$($nexusPairing.token)"
                    $nexusHmac = [System.Security.Cryptography.HMACSHA256]::new([System.Text.Encoding]::ASCII.GetBytes($nexusEditorCredential))
                    try { $nexusSignature = [BitConverter]::ToString($nexusHmac.ComputeHash([System.Text.Encoding]::ASCII.GetBytes($nexusSignatureText))).Replace('-', '').ToLowerInvariant() }
                    finally { $nexusHmac.Dispose() }
                    if ($nexusSignature -cne $nexusPairing.editor_signature) { throw "Unverified Editor pairing; Editor credential was not sent." }
                    $script:nexusBridgeUrl = $nexusPairing.url
                    $nexusHttp.DefaultRequestHeaders.Authorization = [System.Net.Http.Headers.AuthenticationHeaderValue]::new("Bearer", $nexusEditorCredential)
                }
                $response = $nexusHttp.PostAsync($script:nexusBridgeUrl + "/v1/shutdown", $body).GetAwaiter().GetResult()
                try {
                    if (-not $response.IsSuccessStatusCode) { throw "Old bridge cannot stop through the authenticated endpoint. Stop its process manually and retry." }
                } finally { $response.Dispose() }
            } finally { $body.Dispose() }
            Start-Sleep -Seconds 2
            $running = $false
        }
        if (-not $running) {
            $bridgeScript = Join-Path $nexusPluginRoot "Bridge\server.py"
            $nexusPreviousEditorToken = $env:NEXUS_EDITOR_TOKEN
            try {
                $env:NEXUS_EDITOR_TOKEN = $null
                $bridge = Start-Process -FilePath $PythonPath -WorkingDirectory $nexusPluginRoot -WindowStyle Hidden -PassThru `
                    -ArgumentList @("-u", ('"' + $bridgeScript + '"'), "--state-dir", ('"' + $nexusStateDir + '"')) `
                    -RedirectStandardOutput (Join-Path $nexusStateDir "bridge.stdout.log") `
                    -RedirectStandardError (Join-Path $nexusStateDir "bridge.stderr.log")
            } finally { $env:NEXUS_EDITOR_TOKEN = $nexusPreviousEditorToken }
            $deadline = [DateTime]::UtcNow.AddSeconds(20)
            while (-not (Test-NexusBridge)) {
                if ($bridge.HasExited) { throw "Bridge stopped. See $nexusStateDir\bridge.stderr.log." }
                if ([DateTime]::UtcNow -ge $deadline) { throw "Bridge did not become ready. Last health check: $script:nexusBridgeHealthError Logs: $nexusStateDir" }
                Start-Sleep -Milliseconds 200
            }
        }
        Write-Output "Nexus bridge is ready for MotionSmithNexusTest."
    } finally { $nexusHttp.Dispose() }
    return
}
if (-not $NoEditor) {
    $nexusExistingEditor = Get-CimInstance Win32_Process -Filter "Name = 'UnrealEditor.exe'" |
        Where-Object { $_.CommandLine -and $_.CommandLine.Contains($nexusProject) } | Select-Object -First 1
    if ($nexusExistingEditor) {
        Write-Output "Test Editor is already running (PID $($nexusExistingEditor.ProcessId))."
    }
    else {
        # This is the interactive test Editor requested by the user.
        $nexusEditorOptions = @{
            FilePath = $nexusEditor
            WorkingDirectory = $PSScriptRoot
            ArgumentList = @(('"' + $nexusProject + '"'), "-NoSplash", "-NoP4")
            PassThru = $true
        }
        $nexusEditorProcess = Start-Process @nexusEditorOptions
        Write-Output "Test Editor started (PID $($nexusEditorProcess.Id)). Open Window > MotionSmith Nexus."
    }
}
