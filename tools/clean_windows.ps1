# Use only with a trusted delivery. No SDK or system Python required.
using namespace System.Windows.Automation

param(
    [Parameter(Mandatory)][string]$Output,
    [switch]$Interaction
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName UIAutomationClient
$titles = @{
    native = 'Studio Native'
    lua    = 'Studio Application'
    python = 'Studio Application'
    mixed  = 'Studio Scope'
    books  = 'Books Main'
}
$manifest = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'manifest.json') -Raw | ConvertFrom-Json
$packages = @($manifest | Where-Object kind)
if (($packages.kind | Sort-Object) -join ',' -ne 'books,lua,mixed,native,python') {
    throw 'Expected exactly five sample packages'
}
$work = New-Item -ItemType Directory -Path $Output
foreach ($package in $packages) {
    $zip = Join-Path $PSScriptRoot $package.file
    if ((Get-FileHash -LiteralPath $zip).Hash -ne $package.sha256) { throw "Invalid digest $zip" }
    $app = Join-Path $work.FullName $package.kind
    Expand-Archive -LiteralPath $zip -DestinationPath $app
    $meta = Get-Content -LiteralPath (Join-Path $app 'release.json') -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($meta.version -ne $package.version) { throw "Wrong version $zip" }
    $exe = Join-Path $app $meta.args[0]
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = $env:ComSpec
    $start.Arguments = '/d /c start.cmd'
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.WorkingDirectory = $app
    $start.EnvironmentVariables['PATH'] = "$env:SystemRoot\System32"
    $start.EnvironmentVariables['PYTHONHOME'] = 'Z:\not-installed'
    $start.EnvironmentVariables['PYTHONPATH'] = 'Z:\not-installed'
    $data = New-Item -ItemType Directory -Path (Join-Path $work.FullName ($package.kind + '-data'))
    $start.EnvironmentVariables['XDG_DATA_HOME'] = $data.FullName
    $start.EnvironmentVariables['XDG_CONFIG_HOME'] = $data.FullName
    $process = [Diagnostics.Process]::Start($start)
    $deadline = (Get-Date).AddSeconds(20)
    # MainWindowHandle can point to an input indicator owned by this same process.
    $title = [PropertyCondition]::new([AutomationElement]::NameProperty, $titles[$package.kind])
    $window = $null
    do {
        Start-Sleep -Milliseconds 200
        $appProcess = Get-Process -Name ([IO.Path]::GetFileNameWithoutExtension($exe)) -ErrorAction SilentlyContinue |
            Where-Object { $_.Path -eq $exe }
        if ($appProcess) {
            $owner = [PropertyCondition]::new([AutomationElement]::ProcessIdProperty, $appProcess.Id)
            $window = [AutomationElement]::RootElement.FindFirst([TreeScope]::Children, [AndCondition]::new($owner, $title))
        }
    } until ($window -or $process.HasExited -or (Get-Date) -gt $deadline)
    if (!$window) { throw "Window missing for $exe" }
    Start-Sleep -Milliseconds 900
    $window.GetCurrentPattern([WindowPattern]::Pattern).Close()
    if (!$process.WaitForExit(8000) -or $process.ExitCode) {
        throw "Exit failed for $exe"
    }
    Write-Output ("PASS {0} {1} {2}" -f $package.kind, $meta.version, $package.sha256)
}

if ($Interaction) {
    $runner = Join-Path $work.FullName 'observer'
    $archive = Join-Path $PSScriptRoot 'interaction.zip'
    $record = $manifest | Where-Object file -EQ 'interaction.zip'
    if ((Get-FileHash -LiteralPath $archive).Hash -ne $record.sha256) {
        throw 'Invalid interaction archive'
    }
    Expand-Archive -LiteralPath $archive -DestinationPath $runner
    foreach ($package in $packages) {
        $result = Join-Path $work.FullName ($package.kind + '-interaction')
        $zip = Join-Path $PSScriptRoot $package.file
        & (Join-Path $runner 'python.exe') -E -s -B -X utf8 (Join-Path $runner 'tools/studio_release.py') deploy $zip `
            --version $package.version --plan (Join-Path $runner 'tests/release.json') `
            --observe 'count,stats,action,summary' --restart --out $result
        if ($LASTEXITCODE) { throw "Interaction failed for $($package.kind) in $result" }
    }
}
