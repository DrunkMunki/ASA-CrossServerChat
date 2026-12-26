param([switch]$WithTestServer)
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    New-Item -ItemType Directory -Force .deps | Out-Null
    function CheckHash($file, $hash) {
        if ((Get-FileHash $file -Algorithm SHA256).Hash -ne $hash) { throw "Unexpected SHA256: $file" }
    }
    if (!(Test-Path .deps/AsaApi)) {
        gh repo clone ArkServerApi/AsaApi .deps/AsaApi -- --depth 1 --branch 2.11
        if ($LASTEXITCODE) { throw 'SDK download failed' }
    }
    if ((git -C .deps/AsaApi rev-parse HEAD) -ne 'bd376a0422291b0b1bf15a0b7868e7e275605da9') {
        throw 'Expected AsaApi tag 2.11 in .deps/AsaApi'
    }
    if (!(Test-Path .deps/AsaApi_2.11.zip)) {
        gh release download 2.11 -R ArkServerApi/AsaApi -D .deps -p AsaApi_2.11.zip
        if ($LASTEXITCODE) { throw 'AsaApi release download failed' }
    }
    CheckHash .deps/AsaApi_2.11.zip '64F5F1165EF73F3439BBA3794E77E379489167CC385C0AC5C4717CA60AD3E88A'
    if (!(Test-Path .deps/asa-release/Lib/AsaApi.lib)) {
        Expand-Archive .deps/AsaApi_2.11.zip .deps/asa-release
    }
    if (!(Test-Path .deps/connector.msi)) {
        curl.exe -fLsS 'https://dlm.mariadb.com/Connectors/c/connector-c-3.4.9/mariadb-connector-c-3.4.9-win64.msi' -o .deps/connector.msi
        if ($LASTEXITCODE) { throw 'Connector download failed' }
    }
    CheckHash .deps/connector.msi '9E1F530A34F2C2F3A2FC963FFE9D38F2399791ED3FF559FBBC815D92BD9B79B3'
    if (!(Test-Path '.deps/connector/MariaDB/MariaDB Connector C 64-bit/include/mysql.h')) {
        $argsMSI = "/a `"$PWD\.deps\connector.msi`" /qn TARGETDIR=`"$PWD\.deps\connector`""
        $msi = Start-Process msiexec.exe -ArgumentList $argsMSI -PassThru -Wait
        if ($msi.ExitCode) { throw "Connector extraction failed: $($msi.ExitCode)" }
    }
    if (!(Test-Path .deps/COPYING.LIB)) {
        gh api 'repos/mariadb-corporation/mariadb-connector-c/contents/COPYING.LIB?ref=v3.4.9' -H 'Accept: application/vnd.github.raw+json' | Out-File -Encoding utf8 .deps/COPYING.LIB
        if ($LASTEXITCODE) { throw 'Connector license download failed' }
    }
    if ($WithTestServer) {
        if (!(Test-Path .deps/maria.zip)) {
            curl.exe -fsSL 'https://dlm.mariadb.com/MariaDB/mariadb-10.6.20/winx64-packages/mariadb-10.6.20-winx64.zip' -o .deps/maria.zip
            if ($LASTEXITCODE) { throw 'Test database download failed' }
        }
        CheckHash .deps/maria.zip 'DB9C1E4F99EC5441BAFA8AC9D973692AEEADDE79B4A2E54B90ED932A6E69AA35'
        if (!(Test-Path .deps/mariadb-10.6.20-winx64/bin/mariadbd.exe)) {
            tar -xf .deps/maria.zip -C .deps
            if ($LASTEXITCODE) { throw 'Test database extraction failed' }
        }
    }
} finally {
    Pop-Location
}
