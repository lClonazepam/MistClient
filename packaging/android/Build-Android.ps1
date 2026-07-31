param(
    [Parameter(Mandatory = $true)][string]$QtAndroidRoot,
    [Parameter(Mandatory = $true)][string]$QtHostPath,
    [Parameter(Mandatory = $true)][string]$AndroidSdkRoot,
    [Parameter(Mandatory = $true)][string]$AndroidNdkRoot,
    [Parameter(Mandatory = $true)][string]$OpenSslRoot,
    [string]$OutputDir = "E:\Mistrelease",
    [string]$Version = "0.6.2",
    [switch]$Lite,
    [switch]$KeepWorkFiles
)

$ErrorActionPreference = "Stop"
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$flavor = if ($Lite) { "Lite" } else { "Full" }
$workRoot = Join-Path $OutputDir ".mist-android-$($flavor.ToLowerInvariant())"
$buildDir = Join-Path $workRoot "build"
$toolchain = Join-Path $QtAndroidRoot "lib\cmake\Qt6\qt.toolchain.cmake"
$openSslIncludeDir = Join-Path $OpenSslRoot "include"
$openSslCryptoLibrary = Get-ChildItem -LiteralPath $OpenSslRoot -Recurse -Filter "libcrypto.a" | Select-Object -First 1
$openSslSslLibrary = Get-ChildItem -LiteralPath $OpenSslRoot -Recurse -Filter "libssl.a" | Select-Object -First 1
$signingVariables = @(
    "QT_ANDROID_KEYSTORE_PATH",
    "QT_ANDROID_KEYSTORE_ALIAS",
    "QT_ANDROID_KEYSTORE_STORE_PASS",
    "QT_ANDROID_KEYSTORE_KEY_PASS"
)

if (-not $openSslCryptoLibrary -or -not $openSslSslLibrary -or -not (Test-Path -LiteralPath $openSslIncludeDir -PathType Container)) {
    throw "Android OpenSSL installation is incomplete: $OpenSslRoot"
}
foreach ($name in $signingVariables) {
    if ([string]::IsNullOrWhiteSpace([Environment]::GetEnvironmentVariable($name))) {
        throw "$name is required"
    }
}
if (-not (Test-Path -LiteralPath $env:QT_ANDROID_KEYSTORE_PATH -PathType Leaf)) {
    throw "Android release keystore was not found: $env:QT_ANDROID_KEYSTORE_PATH"
}

New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null
if (Test-Path -LiteralPath $workRoot) { Remove-Item -LiteralPath $workRoot -Recurse -Force }

try {
    cmake -S $repoRoot -B $buildDir -G Ninja `
        -DCMAKE_BUILD_TYPE=Release `
        "-DCMAKE_TOOLCHAIN_FILE=$toolchain" `
        "-DQT_HOST_PATH=$QtHostPath" `
        "-DANDROID_SDK_ROOT=$AndroidSdkRoot" `
        "-DANDROID_NDK=$AndroidNdkRoot" `
        "-DOPENSSL_ROOT_DIR=$OpenSslRoot" `
        "-DOPENSSL_INCLUDE_DIR=$openSslIncludeDir" `
        "-DOPENSSL_CRYPTO_LIBRARY=$($openSslCryptoLibrary.FullName)" `
        "-DOPENSSL_SSL_LIBRARY=$($openSslSslLibrary.FullName)" `
        -DOPENSSL_USE_STATIC_LIBS=TRUE `
        "-DMIST_VERSION=$Version" `
        "-DMIST_LITE_DEFAULT=$($Lite.IsPresent.ToString().ToUpperInvariant())" `
        -DQT_ANDROID_SIGN_APK=ON `
        -DMIST_BUILD_QT_UI=ON -DBUILD_TESTING=OFF
    if ($LASTEXITCODE -ne 0) { throw "Android configure failed" }

    cmake --build $buildDir --target mist_client_qt_make_apk --parallel
    if ($LASTEXITCODE -ne 0) { throw "Android APK build failed" }

    $apk = Get-ChildItem -LiteralPath $buildDir -Recurse -Filter "*.apk" |
        Where-Object { $_.Name -notmatch 'unaligned' } |
        Sort-Object LastWriteTime -Descending |
        Select-Object -First 1
    if (-not $apk) { throw "Android APK was not produced" }

    $destination = Join-Path $OutputDir "MIST-Android-$flavor-$Version.apk"
    Copy-Item -LiteralPath $apk.FullName -Destination $destination
    $hash = (Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash.ToLowerInvariant()
    [System.IO.File]::WriteAllText("$destination.sha256", "$hash  $([IO.Path]::GetFileName($destination))`r`n")
    Write-Host "APK:    $destination"
    Write-Host "SHA256: $hash"
}
finally {
    if (-not $KeepWorkFiles -and (Test-Path -LiteralPath $workRoot)) {
        Remove-Item -LiteralPath $workRoot -Recurse -Force
    }
}
