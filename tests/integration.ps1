$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$bin = "$root\.deps\mariadb-10.6.20-winx64\bin"
if (!(Test-Path "$bin\mariadbd.exe")) { throw 'Run setup.ps1 -WithTestServer first.' }
$data = Join-Path "$root\build" ("test-db-" + [guid]::NewGuid().ToString('N'))
$listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
$listener.Start()
$port = $listener.LocalEndpoint.Port
$listener.Stop()
$oldMysqlPwd = $env:MYSQL_PWD
$oldTestPwd = $env:CHAT_TEST_PASSWORD
$server = $null
Push-Location "$root\build"
try {
    $env:CHAT_TEST_PASSWORD = [guid]::NewGuid().ToString('N')
    $env:MYSQL_PWD = $env:CHAT_TEST_PASSWORD
    & "$bin\mariadb-install-db.exe" "--datadir=$data" "--password=$env:CHAT_TEST_PASSWORD" "--port=$port" --silent
    if ($LASTEXITCODE) { throw 'Test database initialization failed' }
    $server = Start-Process "$bin\mariadbd.exe" -PassThru -NoNewWindow -ArgumentList @(
        '--no-defaults', "--datadir=`"$data`"", '--bind-address=127.0.0.1', "--port=$port", '--console'
    )
    $client = @('--no-defaults', '--protocol=tcp', '--host=127.0.0.1', "--port=$port", '--user=root')
    $ready = $false
    for ($i = 0; $i -lt 50 -and !$server.HasExited; ++$i) {
        & "$bin\mariadb-admin.exe" @client ping --silent 2>$null | Out-Null
        if (!$LASTEXITCODE) { $ready = $true; break }
        Start-Sleep -Milliseconds 100
    }
    if (!$ready) { throw 'Test database did not start' }
    & "$bin\mariadb.exe" @client -e 'CREATE DATABASE chat_test CHARACTER SET utf8mb4'
    if ($LASTEXITCODE) { throw 'Cannot create database' }
    Get-Content "$root\schema.sql" -Raw | & "$bin\mariadb.exe" @client chat_test
    if ($LASTEXITCODE) { throw 'Schema failed' }
    & .\Tests.exe ..\config.example.json $port
    if ($LASTEXITCODE) { throw 'Integration tests failed' }
} finally {
    if ($server -and !$server.HasExited) {
        & "$bin\mariadb-admin.exe" @client shutdown
        if (!$server.WaitForExit(10000)) { $server.Kill(); $server.WaitForExit() }
    }
    $env:MYSQL_PWD = $oldMysqlPwd
    $env:CHAT_TEST_PASSWORD = $oldTestPwd
    Pop-Location
    if (Test-Path $data) { Remove-Item -LiteralPath $data -Recurse -Force }
}
