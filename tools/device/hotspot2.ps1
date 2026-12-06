$ErrorActionPreference = 'Continue'
$log = 'C:\Users\33972\ydpen\elevated.log'
function L($m) { $m | Tee-Object -FilePath $log -Append }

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
$mgr = [Windows.Networking.NetworkOperators.NetworkOperatorTetheringManager]::CreateFromConnectionProfile($profile)

L "STATE_BEFORE: $($mgr.TetheringOperationalState)"
if ($mgr.TetheringOperationalState -ne 'Off') {
    Await ($mgr.StopTetheringAsync()) ([Windows.Networking.NetworkOperators.NetworkOperatorTetheringOperationResult]) | Out-Null
    L "stopped"
    Start-Sleep -Seconds 2
}

$cfg = $mgr.GetCurrentAccessPointConfiguration()
$cfg.Ssid = 'YDPEN'
$cfg.Passphrase = 'ydpen12345'
$r1 = Await ($mgr.ConfigureAccessPointAsync($cfg)) ([Windows.Networking.NetworkOperators.NetworkOperatorTetheringOperationResult])
L "CONFIG: $($r1.Status) $($r1.AdditionalErrorMessage)"

$r2 = Await ($mgr.StartTetheringAsync()) ([Windows.Networking.NetworkOperators.NetworkOperatorTetheringOperationResult])
L "START: $($r2.Status) $($r2.AdditionalErrorMessage)"
L "STATE: $($mgr.TetheringOperationalState)"

$cfg2 = $mgr.GetCurrentAccessPointConfiguration()
L "SSID: $($cfg2.Ssid)"
L "PASS: $($cfg2.Passphrase)"

Start-Sleep -Seconds 3
L "--- dns test ---"
try { (Resolve-DnsName -Name iotapi.abupdate.com -Server 192.168.137.1 -DnsOnly -ErrorAction Stop | Select-Object Name,IPAddress | Out-String) | ForEach-Object { L "DNS: $_" } }
catch { L "DNS_ERR: $($_.Exception.Message)" }
