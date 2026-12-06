$ErrorActionPreference = 'Continue'
$log = 'C:\Users\33972\ydpen\elevated.log'
function L($m) { $m | Tee-Object -FilePath $log -Append }

"=== start $(Get-Date -Format o) ===" | Out-File -FilePath $log -Encoding utf8

# ---------- 1. hosts ----------
$hosts = 'C:\Windows\System32\drivers\etc\hosts'
$bak = 'C:\Users\33972\ydpen\hosts.bak'
if (-not (Test-Path $bak)) { Copy-Item $hosts $bak -Force }
$content = Get-Content $hosts -Raw
if ($content -notmatch 'iotapi\.abupdate\.com') {
    Add-Content -Path $hosts -Value "`r`n192.168.137.1 iotapi.abupdate.com"
    L "HOSTS: added 192.168.137.1 iotapi.abupdate.com"
} else {
    L "HOSTS: entry already exists"
}

# ---------- 2. mobile hotspot ----------
$code = @'
Add-Type -AssemblyName System.Runtime.WindowsRuntime
$asTaskGeneric = ([System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object {
    $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1'
})[0]
function Await($WinRtTask, $ResultType) {
    $asTask = $asTaskGeneric.MakeGenericMethod($ResultType)
    $netTask = $asTask.Invoke($null, @($WinRtTask))
    $netTask.Wait(-1) | Out-Null
    $netTask.Result
}
[Windows.Networking.Connectivity.NetworkInformation,Windows.Networking.Connectivity,ContentType=WindowsRuntime] | Out-Null
[Windows.Networking.NetworkOperators.NetworkOperatorTetheringManager,Windows.Networking.NetworkOperators,ContentType=WindowsRuntime] | Out-Null

$profile = [Windows.Networking.Connectivity.NetworkInformation]::GetInternetConnectionProfile()
if (-not $profile) { Write-Output "NO_INTERNET_PROFILE"; exit 1 }
Write-Output "PROFILE: $($profile.ProfileName)"

$mgr = [Windows.Networking.NetworkOperators.NetworkOperatorTetheringManager]::CreateFromConnectionProfile($profile)
$cfg = $mgr.GetCurrentAccessPointConfiguration()
Write-Output "SSID_BEFORE: $($cfg.Ssid)"
$cfg.Ssid = 'YDPEN'
$cfg.Passphrase = 'ydpen12345'
$mgr.ConfigureAccessPointAsync($cfg).GetResults() | Out-Null
Write-Output "CONFIG_OK"

$r = Await ($mgr.StartTetheringAsync()) ([Windows.Networking.NetworkOperators.NetworkOperatorTetheringOperationResult])
Write-Output "START_STATUS: $($r.Status)  $($r.AdditionalErrorMessage)"
Write-Output "STATE: $($mgr.TetheringOperationalState)"
'@

$tmp = 'C:\Users\33972\ydpen\hotspot.ps1'
$code | Out-File -FilePath $tmp -Encoding utf8
$out = & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $tmp 2>&1
$out | ForEach-Object { L "HOTSPOT: $_" }

# ---------- 3. verify ----------
Start-Sleep -Seconds 4
L "--- adapters ---"
(Get-NetIPAddress -AddressFamily IPv4 | Where-Object { $_.IPAddress -like '192.168.137.*' } | ForEach-Object { "$($_.InterfaceAlias) = $($_.IPAddress)" }) | ForEach-Object { L $_ }

L "--- dns hijack test via ICS ---"
$dns = & nslookup iotapi.abupdate.com 192.168.137.1 2>&1
$dns | ForEach-Object { L "DNS: $_" }

L "--- firewall 80 ---"
New-NetFirewallRule -DisplayName 'ydpen-ota-80' -Direction Inbound -Protocol TCP -LocalPort 80 -Action Allow -Profile Any -ErrorAction SilentlyContinue | Out-Null
L "FIREWALL: ok"

"=== done ===" | Out-File -FilePath $log -Append -Encoding utf8
