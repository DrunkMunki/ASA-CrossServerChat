$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$version = (Get-Content "$PSScriptRoot\dist\CrossServerChat\PluginInfo.json" -Raw | ConvertFrom-Json).Version
if ("$version" -notmatch '^\d+(\.\d+)*$') { throw 'Invalid plugin version in PluginInfo.json' }
$destination = Join-Path $PSScriptRoot "dist\CrossServerChat-$version-win64.zip"
$stream = [IO.File]::Create($destination)
try {
    $zip = [IO.Compression.ZipArchive]::new($stream, [IO.Compression.ZipArchiveMode]::Create)
    function AddEntry($source, $entry) {
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, (Join-Path $PSScriptRoot $source), $entry) | Out-Null
    }
    # Allow only release assets. Never archive a deployment config or the reference files.
    foreach ($file in @('CrossServerChat.dll','libmariadb.dll','PluginInfo.json','COPYING.LIB','AsaApi-LICENSE.txt','THIRD-PARTY.txt')) {
        AddEntry "dist/CrossServerChat/$file" "CrossServerChat/$file"
    }
    AddEntry 'config.example.json' 'CrossServerChat/config.json'
    AddEntry 'schema.sql' 'schema.sql'
    AddEntry 'README.md' 'README.md'
} finally {
    if ($zip) { $zip.Dispose() }
    $stream.Dispose()
}
Write-Host "Packaged $destination"
