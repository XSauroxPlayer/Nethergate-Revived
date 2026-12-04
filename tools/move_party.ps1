# Moves party members of a running Nethergate.exe: -Pos "29,24 29,25 28,25 30,25" (x,y per PC, from PC 0).
param([string]$Pos)
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class P {
    [DllImport("kernel32.dll")] public static extern IntPtr OpenProcess(uint a, bool i, int pid);
    [DllImport("kernel32.dll")] public static extern bool WriteProcessMemory(IntPtr h, IntPtr addr, byte[] buf, int n, out int w);
}
"@
$p = Get-Process Nethergate -ErrorAction Stop | Select-Object -First 1
$h = [P]::OpenProcess(0x38, $false, $p.Id)
$i = 0
foreach ($xy in ($Pos -split " " | Where-Object { $_ })) {
    $x, $y = $xy -split ","
    $w = 0
    [P]::WriteProcessMemory($h, [IntPtr](0x47cc8a + $i * 0x210), [byte[]]@([byte]$x, [byte]$y), 2, [ref]$w) | Out-Null
    "PC $i -> $x,$y ($w bytes)"
    if ($i -eq 0) {
        # the party's position copies (view centre, saved position)
        foreach ($addr in 0x4ad484, 0x4a728a) { [P]::WriteProcessMemory($h, [IntPtr]$addr, [byte[]]@([byte]$x, [byte]$y), 2, [ref]$w) | Out-Null }
    }
    $i++
}
