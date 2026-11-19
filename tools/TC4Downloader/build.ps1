$ErrorActionPreference = 'Stop'
$compiler = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
$output = Join-Path $PSScriptRoot 'bin'
New-Item -ItemType Directory -Path $output -Force | Out-Null
& $compiler /nologo /codepage:65001 /target:winexe /platform:x64 /optimize+ /warnaserror+ `
    /r:System.Windows.Forms.dll /r:System.Drawing.dll /r:System.Web.Extensions.dll `
    ("/out:" + (Join-Path $output 'TC4Downloader.exe')) `
    (Join-Path $PSScriptRoot 'Core.cs') (Join-Path $PSScriptRoot 'App.cs')
if ($LASTEXITCODE -ne 0) { throw 'Application compilation failed.' }
& $compiler /nologo /codepage:65001 /target:exe /platform:x64 /optimize+ /warnaserror+ /r:System.Web.Extensions.dll `
    ("/out:" + (Join-Path $output 'TC4Downloader.Tests.exe')) `
    (Join-Path $PSScriptRoot 'Core.cs') (Join-Path $PSScriptRoot 'Tests.cs')
if ($LASTEXITCODE -ne 0) { throw 'Test compilation failed.' }
& (Join-Path $output 'TC4Downloader.Tests.exe') (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
if ($LASTEXITCODE -ne 0) { throw 'Tests failed.' }
