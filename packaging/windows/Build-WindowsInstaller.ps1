param(
    [string]$OutputDir = "E:\Mistrelease",
    [string]$VcpkgRoot = "D:\vcpkg",
    [string]$Version = "0.5.0",
    [switch]$KeepWorkFiles
)

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$outputPath = [System.IO.Path]::GetFullPath($OutputDir)
$workRoot = Join-Path $outputPath ".mist-package-work"
$buildDir = Join-Path $workRoot "build"
$stageDir = Join-Path $workRoot "app"
$profileDir = Join-Path $workRoot "profile"
$diagnosticLog = Join-Path $workRoot "launch.log"
$toolchain = Join-Path $VcpkgRoot "scripts\buildsystems\vcpkg.cmake"
$deployQt = Join-Path $VcpkgRoot "installed\x64-windows\tools\Qt6\bin\windeployqt.exe"
$installerScript = Join-Path $PSScriptRoot "Mist.iss"
$installerName = "MIST-Desktop-$Version-Setup-x64.exe"
$installerPath = Join-Path $outputPath $installerName
$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"

$isccCandidates = @(
    (Join-Path $env:LOCALAPPDATA "Programs\Inno Setup 6\ISCC.exe"),
    "C:\Program Files (x86)\Inno Setup 6\ISCC.exe",
    "C:\Program Files\Inno Setup 6\ISCC.exe"
)
$iscc = $isccCandidates | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1

if (-not (Test-Path -LiteralPath $toolchain)) { throw "vcpkg toolchain not found: $toolchain" }
if (-not (Test-Path -LiteralPath $deployQt)) { throw "windeployqt not found: $deployQt" }
if (-not $iscc) { throw "Inno Setup 6 compiler was not found" }
if (-not (Test-Path -LiteralPath $vswhere)) { throw "Visual Studio locator was not found" }

New-Item -ItemType Directory -Force -Path $outputPath | Out-Null
if (Test-Path -LiteralPath $workRoot) {
    Remove-Item -LiteralPath $workRoot -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $stageDir, $profileDir | Out-Null

try {
    & cmake -S $repoRoot -B $buildDir `
        "-DCMAKE_TOOLCHAIN_FILE=$toolchain" `
        -DVCPKG_TARGET_TRIPLET=x64-windows `
        -DMIST_BUILD_QT_UI=ON `
        -DBUILD_TESTING=OFF
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }

    & cmake --build $buildDir --config Release --target mist_client_qt --parallel
    if ($LASTEXITCODE -ne 0) { throw "Release build failed" }

    $builtExe = Join-Path $buildDir "Release\mist_client_qt.exe"
    if (-not (Test-Path -LiteralPath $builtExe)) { throw "Built client was not found: $builtExe" }
    Copy-Item -LiteralPath $builtExe -Destination (Join-Path $stageDir "MIST.exe")
	Copy-Item -LiteralPath $builtExe -Destination (Join-Path $stageDir "MIST-Lite.exe")
    Copy-Item -Path (Join-Path $buildDir "Release\*.dll") -Destination $stageDir

    & $deployQt --release --verbose 0 --qmldir (Join-Path $repoRoot "src\client\qt\qml") `
        --dir $stageDir --no-translations (Join-Path $stageDir "MIST.exe")
    if ($LASTEXITCODE -ne 0) { throw "Qt runtime deployment failed" }
    Copy-Item -LiteralPath (Join-Path $VcpkgRoot "installed\x64-windows\bin\jpeg62.dll") `
        -Destination $stageDir
    [System.IO.File]::WriteAllText(
        (Join-Path $stageDir "qt.conf"),
        "[Paths]`r`nPrefix=.`r`nPlugins=.`r`nQmlImports=qml`r`n"
    )

    $platformPlugin = Join-Path $stageDir "platforms\qwindows.dll"
    if (-not (Test-Path -LiteralPath $platformPlugin)) {
        throw "Qt Windows platform plugin was not deployed"
    }

    $vsInstall = & $vswhere -latest -products * `
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($LASTEXITCODE -ne 0 -or -not $vsInstall) { throw "Visual C++ build tools were not found" }
    $redistRoot = Join-Path $vsInstall "VC\Redist\MSVC"
    $crtDir = Get-ChildItem -LiteralPath $redistRoot -Directory |
        Where-Object { $_.Name -match '^\d+\.\d+\.\d+$' } |
        Sort-Object { [version]$_.Name } -Descending |
        ForEach-Object {
            Get-ChildItem -LiteralPath (Join-Path $_.FullName "x64") -Directory -Filter "Microsoft.VC*.CRT" |
                Select-Object -First 1
        } |
        Select-Object -First 1
    if (-not $crtDir) { throw "Visual C++ x64 redistributable runtime was not found" }
    Copy-Item -Path (Join-Path $crtDir.FullName "*.dll") -Destination $stageDir

    $startInfo = [System.Diagnostics.ProcessStartInfo]::new()
    $startInfo.FileName = Join-Path $stageDir "MIST.exe"
    $startInfo.WorkingDirectory = $stageDir
    $startInfo.UseShellExecute = $false
    $startInfo.CreateNoWindow = $true
    $startInfo.RedirectStandardOutput = $true
    $startInfo.RedirectStandardError = $true
    $startInfo.EnvironmentVariables["PATH"] = "$env:SystemRoot\System32;$env:SystemRoot"
    $startInfo.EnvironmentVariables["USERPROFILE"] = $profileDir
    $startInfo.EnvironmentVariables["HOME"] = $profileDir
    $startInfo.EnvironmentVariables["MIST_SERVER_URL"] = "http://127.0.0.1:9"
    $startInfo.EnvironmentVariables["MIST_DIAGNOSTIC_LOG"] = $diagnosticLog
    $startInfo.EnvironmentVariables["QT_DEBUG_PLUGINS"] = "1"
    $process = [System.Diagnostics.Process]::Start($startInfo)
    Start-Sleep -Seconds 4
    $process.Refresh()
    if ($process.HasExited) {
        $diagnostics = $process.StandardError.ReadToEnd()
        if (Test-Path -LiteralPath $diagnosticLog) {
            $diagnostics += "`n" + (Get-Content -LiteralPath $diagnosticLog -Raw)
        }
        throw "Standalone client exited during launch verification with code $($process.ExitCode):`n$diagnostics"
    }
    $process.Kill()
    $process.WaitForExit()

    & $iscc "/DSourceDir=$stageDir" "/DOutputDir=$outputPath" `
        "/DAppVersion=$Version" "/DRepoRoot=$repoRoot" $installerScript
    if ($LASTEXITCODE -ne 0) { throw "Installer compilation failed" }
    if (-not (Test-Path -LiteralPath $installerPath)) {
        throw "Installer was not produced: $installerPath"
    }

    $hash = (Get-FileHash -LiteralPath $installerPath -Algorithm SHA256).Hash.ToLowerInvariant()
    $hashPath = "$installerPath.sha256"
    [System.IO.File]::WriteAllText($hashPath, "$hash  $installerName`r`n")
    Write-Host "Installer: $installerPath"
    Write-Host "SHA256:   $hash"
}
finally {
    if (-not $KeepWorkFiles -and (Test-Path -LiteralPath $workRoot)) {
        Remove-Item -LiteralPath $workRoot -Recurse -Force
    }
}
