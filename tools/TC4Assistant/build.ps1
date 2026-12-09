param([string]$Onnx2cDirectory, [switch]$Test)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$compiler = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
$work = Join-Path $root '.build\downloader'
$converter = if ($Onnx2cDirectory) { Join-Path $Onnx2cDirectory 'onnx2c.exe' } else { $env:TC4_ONNX2C_EXE }
if (!$converter -or !(Test-Path -LiteralPath $converter -PathType Leaf)) {
    throw 'Pass -Onnx2cDirectory or set TC4_ONNX2C_EXE to the PPU conversion executable.'
}
New-Item -ItemType Directory -Path $work -Force | Out-Null
$modelTools = Join-Path $PSScriptRoot 'model_tools'
$resources = @("/resource:$converter,TC4Assistant.onnx2c.exe")
foreach ($file in 'deploy_model.py', 'check_model.py', 'model_contract.py') {
    $resources += "/resource:$(Join-Path $modelTools $file),TC4Assistant.$file"
}
$release = Join-Path (Split-Path $converter) 'ReleaseNotes.txt'
if (Test-Path -LiteralPath $release) {
    $resources += "/resource:$release,TC4Assistant.ONNX2C-ReleaseNotes.txt"
}
$artifact = Join-Path $work 'TC4Assistant.exe'
& $compiler /nologo /codepage:65001 /target:winexe /platform:x64 /optimize+ /warnaserror+ `
    /r:System.Windows.Forms.dll /r:System.Drawing.dll /r:System.Web.Extensions.dll `
    "/out:$artifact" @resources `
    (Join-Path $PSScriptRoot 'src\Core.cs') (Join-Path $PSScriptRoot 'src\App.cs') (Join-Path $PSScriptRoot 'src\ModelDeployment.cs')
if ($LASTEXITCODE -ne 0) { throw 'Application compilation failed.' }
if ($Test) {
    $tests = Join-Path $work 'TC4Assistant.Tests.exe'
    & $compiler /nologo /codepage:65001 /target:exe /platform:x64 /optimize+ /warnaserror+ /r:System.Web.Extensions.dll `
        "/out:$tests" (Join-Path $PSScriptRoot 'src\Core.cs') (Join-Path $PSScriptRoot 'tests\Tests.cs')
    if ($LASTEXITCODE -ne 0) { throw 'Test compilation failed.' }
    & $tests $root
    if ($LASTEXITCODE -ne 0) { throw 'Tests failed.' }
}
Copy-Item -LiteralPath $artifact -Destination (Join-Path $root 'tools\TC4Assistant.exe') -Force
