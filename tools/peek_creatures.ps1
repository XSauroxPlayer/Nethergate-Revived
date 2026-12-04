# Reads the creature table of a running Nethergate.exe: index, personality (+0x7a), x/y (+0x8a), word at +0x76.
param([int]$Count = 80)
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class M {
    [DllImport("kernel32.dll")] public static extern IntPtr OpenProcess(uint a, bool i, int pid);
    [DllImport("kernel32.dll")] public static extern bool ReadProcessMemory(IntPtr h, IntPtr addr, byte[] buf, int n, out int read);
}
"@
$p = Get-Process Nethergate -ErrorAction Stop | Select-Object -First 1
$h = [M]::OpenProcess(0x10, $false, $p.Id)
$buf = New-Object byte[] (0x210 * $Count)
$n = 0
[M]::ReadProcessMemory($h, [IntPtr]0x47cc60, $buf, $buf.Length, [ref]$n) | Out-Null
for ($i = 0; $i -lt $Count; $i++) {
    $b = $i * 0x210
    $pers = [BitConverter]::ToInt16($buf, $b + 0x1a)
    $kind = [BitConverter]::ToInt16($buf, $b + 0x16)
    $x = [sbyte]$buf[$b + 0x2a]; $y = [sbyte]$buf[$b + 0x2b]
    $active = $buf[$b + 0x30]
    if ($x -ne 0 -or $y -ne 0) { "{0,3} kind {1,5} pers {2,5} at {3},{4} flag {5}" -f $i, $kind, $pers, $x, $y, $active }
}
