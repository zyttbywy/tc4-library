[CmdletBinding()]
param(
    [string]$ACSPath = $env:TC4_ACS_PATH
)

$ErrorActionPreference = 'Stop'
if (-not $ACSPath) {
    $ACSPath = 'C:\Infineon\AURIX-Configuration-Studio-1.0.22\eclipse'
}
$launcher = Join-Path $ACSPath 'AURIX-configuration-studioc.exe'
if (-not (Test-Path -LiteralPath $launcher)) {
    throw 'ACS not found. Set TC4_ACS_PATH or pass -ACSPath pointing to its eclipse folder.'
}

$output = Join-Path $PSScriptRoot '.build'
New-Item -ItemType Directory -Path $output -Force | Out-Null
$ini = Join-Path $output 'headless.ini'
# The GUI's -showlocation option is rejected by the CDT headless builder.
Get-Content -LiteralPath (Join-Path $ACSPath 'AURIX-configuration-studio.ini') |
    Where-Object { $_ -ne '-showlocation' } |
    Set-Content -LiteralPath $ini -Encoding ASCII
$stdout = Join-Path $output 'build.log'
$stderr = Join-Path $output 'launcher.stderr.log'
$arguments = @(
    '--launcher.ini', ('"{0}"' -f $ini),
    '-nosplash', '--launcher.suppressErrors',
    '-application', 'org.eclipse.cdt.managedbuilder.core.headlessbuild',
    '-data', ('"{0}"' -f (Join-Path $output 'workspace')),
    '-import', ('"{0}"' -f (Join-Path $PSScriptRoot 'TC4_PPU')),
    '-import', ('"{0}"' -f (Join-Path $PSScriptRoot 'TC4')),
    '-no-indexer', '-printErrorMarkers', '-cleanBuild', 'all'
)
$originalPath = $env:PATH
try {
    $env:PATH = "$ACSPath\tools;$ACSPath\tricore-gcc11\bin;$ACSPath\arc-llvm\bin;$originalPath"
    Write-Host 'Rebuilding TC4_PPU and TC4. Log:' $stdout
    $process = Start-Process -FilePath $launcher -ArgumentList $arguments -WindowStyle Hidden `
        -RedirectStandardOutput $stdout -RedirectStandardError $stderr -Wait -PassThru
    if ($process.ExitCode -ne 0) {
        Get-Content -LiteralPath $stdout -Tail 50
        Get-Content -LiteralPath $stderr -Tail 20
        throw "ACS build failed: exit $($process.ExitCode)"
    }
    $log = Get-Content -LiteralPath $stdout -Raw
    if ($log -notmatch 'Headless build completed successfully') {
        throw "No successful build marker. See $stdout"
    }
    $diagnostics = @($log -split '\r?\n' | Where-Object { $_ -match '\b(warning|error):' })
    if ($diagnostics.Count) {
        $diagnostics | Write-Host
        throw "Compiler diagnostics found. See $stdout"
    }
    foreach ($project in @('TC4', 'TC4_PPU')) {
        foreach ($extension in @('elf', 'hex')) {
            $artifact = Join-Path $PSScriptRoot "$project\Debug\$project.$extension"
            if (-not (Test-Path -LiteralPath $artifact)) { throw "Missing output: $artifact" }
        }
    }
    Write-Host 'PASS: TC4 and TC4_PPU rebuilt with no compiler warnings or errors.'
    Write-Host 'Outputs: TC4/Debug and TC4_PPU/Debug'
} finally {
    $env:PATH = $originalPath
}
