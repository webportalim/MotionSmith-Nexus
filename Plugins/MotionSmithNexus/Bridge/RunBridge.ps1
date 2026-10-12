param(
    [Parameter(Mandatory = $true)][string]$ProjectPath,
    [string]$PythonPath = "python.exe"
)
$ErrorActionPreference = "Stop"
$nexusProjectPath = (Resolve-Path -LiteralPath $ProjectPath).Path
if (-not (Get-ChildItem -LiteralPath $nexusProjectPath -Filter *.uproject -File)) {
    throw "ProjectPath must contain the host Unreal .uproject file."
}
$nexusStatePath = Join-Path $nexusProjectPath "Saved\MotionSmithNexus"
& $PythonPath (Join-Path $PSScriptRoot "server.py") --state-dir $nexusStatePath
exit $LASTEXITCODE
