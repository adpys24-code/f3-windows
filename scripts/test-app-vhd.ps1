#Requires -RunAsAdministrator
<#
.SYNOPSIS
Runs the F3 app against a virtual disk (VHD), for checking it end to end.

.DESCRIPTION
Creates a 1 GiB VHD with one exFAT volume, starts f3-windows.exe, and
waits for it to close. With "Show all drives" ticked, the VHD shows as
Virtual. When the app closes, the VHD is detached and deleted; no other
disk is touched.

Run it from a PowerShell opened with "Run as administrator":

    powershell -ExecutionPolicy Bypass -File scripts\test-app-vhd.ps1
#>
param(
	[string]$Exe = (Join-Path $PSScriptRoot '..\build\f3-windows.exe'),
	[int]$SizeMB = 1024
)

$ErrorActionPreference = 'Stop'
$Exe = (Resolve-Path $Exe).Path
$Vhd = Join-Path $env:TEMP "f3-app-test-$PID.vhd"

function Invoke-DiskPart([string[]]$Commands) {
	$script = New-TemporaryFile
	try {
		Set-Content -Path $script -Value $Commands -Encoding ASCII
		$output = diskpart /s $script.FullName
		if ($LASTEXITCODE -ne 0) {
			throw "diskpart failed:`n$($output -join "`n")"
		}
	} finally {
		Remove-Item $script -Force
	}
}

# Detach with the virtual disk API rather than diskpart, which goes
# through the Virtual Disk Service and hangs if that service does.
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class F3AppVirtDisk {
	[StructLayout(LayoutKind.Sequential)]
	struct StorageType { public uint DeviceId; public Guid VendorId; }
	[DllImport("virtdisk.dll", CharSet = CharSet.Unicode)]
	static extern uint OpenVirtualDisk(ref StorageType type, string path,
		uint access, uint flags, IntPtr parameters, out IntPtr handle);
	[DllImport("virtdisk.dll")]
	static extern uint DetachVirtualDisk(IntPtr handle, uint flags, uint providerFlags);
	[DllImport("kernel32.dll")]
	static extern bool CloseHandle(IntPtr handle);
	// Return 0 or a Windows error code.
	public static uint Detach(string path) {
		StorageType type = new StorageType();
		type.DeviceId = 2; // VIRTUAL_STORAGE_TYPE_DEVICE_VHD
		type.VendorId = new Guid("EC984AEC-A0F9-47e9-901F-71415A66345B");
		IntPtr handle;
		uint error = OpenVirtualDisk(ref type, path, 0x00040000, 0, IntPtr.Zero, out handle);
		if (error != 0)
			return error;
		error = DetachVirtualDisk(handle, 0, 0);
		CloseHandle(handle);
		return error;
	}
}
'@

$attached = $false
try {
	Write-Host "Creating a $SizeMB MB VHD at $Vhd"
	Invoke-DiskPart @(
		"create vdisk file=`"$Vhd`" maximum=$SizeMB type=expandable",
		"select vdisk file=`"$Vhd`"",
		'attach vdisk',
		'convert mbr',
		'create partition primary',
		'format fs=exfat quick label=F3TEST',
		'assign')
	$attached = $true
	$number = (Get-DiskImage -ImagePath $Vhd | Get-Disk).Number
	$letter = (Get-Partition -DiskNumber $number |
		Where-Object DriveLetter | Select-Object -First 1).DriveLetter
	Write-Host "The VHD is disk $number, volume $($letter):."
	Write-Host 'Tick "Show all drives" in the app to see it. Close the app when done.'
	Start-Process -FilePath $Exe -Wait
} finally {
	if ($attached) {
		$detachError = [F3AppVirtDisk]::Detach($Vhd)
		if ($detachError) {
			Write-Host "Cannot detach $Vhd`: $(([ComponentModel.Win32Exception][int]$detachError).Message)"
		}
	}
	Remove-Item $Vhd -Force -ErrorAction SilentlyContinue
	if (Test-Path $Vhd) {
		Write-Host "$Vhd is left behind; detach it in Disk Management and delete it"
	}
}
