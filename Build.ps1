param(
 [Parameter(Mandatory=$true)][version]$Version,
 [string]$Zig="zig",
 [switch]$Sign,
 [switch]$Publish,
 [string]$Gh="gh"
)
$ErrorActionPreference="Stop"
Set-Location $PSScriptRoot
if ($Version.Build -lt 0 -or $Version.Revision -ne -1) {throw "Use major.minor.patch"}
if($Publish){
 if((git status --porcelain) -or (git branch --show-current) -ne "main"){throw "Commit changes on main before publishing."}
 $Sign=$true
}
New-Item -ItemType Directory -Force dist | Out-Null
& $Zig c++ main.cpp app.rc -O2 -DSTRSAFE_NO_DEPRECATE -municode '-Wl,--subsystem,windows' -lole32 -loleaut32 -lstrmiids -luuid -lgdi32 -lgdiplus -ld3d11 -ldxgi -ld3dcompiler_47 -lwinmm -lshell32 -luser32 -ldwmapi -o dist\Capture.exe
if($LASTEXITCODE){throw "Capture build failed"}
"static class Build { public const string Version = ""$Version""; }" | Set-Content dist\Version.cs -Encoding ascii
$compiler="$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
& $compiler /nologo /target:winexe /platform:x64 /optimize+ /win32icon:Trevor.ico /resource:dist\Capture.exe,Capture.exe /resource:public.xml,public.xml /out:dist\TrevorSetup.exe Setup.cs dist\Version.cs
if($LASTEXITCODE){throw "Installer build failed"}
if($Sign){
 $params=[Security.Cryptography.CspParameters]::new(24)
 $params.KeyContainerName="TrevorStudioRelease-v1"
 $params.Flags=[Security.Cryptography.CspProviderFlags]::UseExistingKey
 $rsa=[Security.Cryptography.RSACryptoServiceProvider]::new($params)
 if($rsa.ToXmlString($false) -cne (Get-Content public.xml -Raw).Trim()){throw "Not the release key"}
 $sha=[Security.Cryptography.SHA256]::Create()
 $digest=[Convert]::ToBase64String($sha.ComputeHash([IO.File]::ReadAllBytes((Resolve-Path dist\TrevorSetup.exe))))
 $text="$Version|$digest"
 $sig=$rsa.SignData([Text.Encoding]::ASCII.GetBytes($text),[Security.Cryptography.HashAlgorithmName]::SHA256,[Security.Cryptography.RSASignaturePadding]::Pkcs1)
 "$text|$([Convert]::ToBase64String($sig))" | Set-Content dist\release.txt -Encoding ascii
 $rsa.Dispose()
}
if($Publish){
 $repo="teejksd/trevors-ps5-studio"
 git push origin main
 if($LASTEXITCODE){throw "Push failed"}
 & $Gh release create "v$Version" dist\TrevorSetup.exe dist\release.txt --repo $repo --target (git rev-parse HEAD) --title "Trevor's PS5 Studio $Version" --generate-notes --latest
 if($LASTEXITCODE){throw "Release failed"}
}

