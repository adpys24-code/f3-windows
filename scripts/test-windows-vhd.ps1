#Requires -RunAsAdministrator
<#
.SYNOPSIS
Tests the programs of F3 on a virtual disk (VHD).

.DESCRIPTION
This is the Windows counterpart of the test with a loop device in
.github/workflows/test.yml. It creates a small VHD. First, an exFAT volume
filling it is used to check that f3write, f3read and f3speed read from the
disk rather than from the cache. Then a FAT32 volume holding a canary file
is used to check f3probe, f3brew, and f3fix. The VHD is removed at the end;
no other disk is touched.

Run it from a PowerShell opened with "Run as administrator":

    powershell -ExecutionPolicy Bypass -File scripts\test-windows-vhd.ps1
#>
param(
	[string]$BuildDir = (Join-Path $PSScriptRoot '..\build'),
	[int]$SizeMB = 300
)

$ErrorActionPreference = 'Stop'
$BuildDir = (Resolve-Path $BuildDir).Path
$Vhd = Join-Path $env:TEMP "f3-test-$PID.vhd"
$Log = Join-Path $BuildDir 'test-windows-vhd.log'
$Failures = 0

Set-Content -Path $Log -Value "F3 VHD test, $(Get-Date -Format s)" -Encoding UTF8

function Write-Log([string]$Text) {
	Write-Host $Text
	Add-Content -Path $Log -Value $Text -Encoding UTF8
}

function Test-Result([string]$Name, [bool]$Ok) {
	if ($Ok) {
		Write-Log "PASS: $Name"
	} else {
		Write-Log "FAIL: $Name"
		$script:Failures++
	}
}

# Run a program of F3, log its output, and check its exit code.
function Invoke-F3([string]$Program, [int]$ExpectedExit, [string[]]$Arguments) {
	# With 'Stop', Windows PowerShell 5.1 turns the first line that
	# a native program writes to stderr into a terminating error.
	$ErrorActionPreference = 'Continue'
	$exe = Join-Path $BuildDir "$Program.exe"
	Write-Log ""
	Write-Log "> $Program $($Arguments -join ' ')"
	$output = & $exe @Arguments 2>&1 | ForEach-Object { "$_" }
	$exit = $LASTEXITCODE
	$output | ForEach-Object { Write-Log "  $_" }
	Test-Result "$Program $($Arguments -join ' ') exits with $ExpectedExit (got $exit)" ($exit -eq $ExpectedExit)
	return ($output -join "`n")
}

# The bytes read from the disk so far, from its raw performance counter;
# $null when Windows has no counter for the disk.
function Get-DiskReadBytes([int]$Number) {
	$all = @(Get-CimInstance Win32_PerfRawData_PerfDisk_PhysicalDisk)
	$disk = $all | Where-Object { $_.Name -match "^$Number( |$)" }
	if (-not $disk) {
		Write-Log "No read counter for disk $Number among: $(($all | ForEach-Object Name) -join ', ')"
		return $null
	}
	return [uint64]$disk.DiskReadBytesPersec
}

# Check that reading $Bytes raised the disk's read counter by at least 95%
# of them, so the data came from the disk and not from the cache.
function Test-ReadFromDisk([string]$Name, $Bytes, $Before, $After) {
	$ok = $null -ne $Before -and $null -ne $After -and $Bytes -gt 0 -and
		($After - $Before) -ge 0.95 * $Bytes
	if ($null -ne $Before -and $null -ne $After) {
		Write-Log "$Name read $Bytes bytes; the disk read $($After - $Before)"
	}
	Test-Result "$Name reads from the disk, not the cache" $ok
}

# The drive letter of a partition, assigning one if needed.
function Get-TestLetter([int]$Number, [int]$PartitionNumber) {
	$part = Get-Partition -DiskNumber $Number -PartitionNumber $PartitionNumber
	if (-not ($part.DriveLetter -and $part.DriveLetter -ne [char]0)) {
		Add-PartitionAccessPath -DiskNumber $Number `
			-PartitionNumber $PartitionNumber -AssignDriveLetter
		$part = Get-Partition -DiskNumber $Number -PartitionNumber $PartitionNumber
	}
	return $part.DriveLetter
}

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
public static class F3VirtDisk {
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

# Ask Windows for the partition style and the partition of the disk.
# Return $null if Windows does not answer within $TimeoutSec, which
# happens when it has lost track of a volume of the disk.
function Get-TestLayout([int]$Number, [int]$TimeoutSec = 60) {
	$job = Start-Job -ArgumentList $Number {
		param($Number)
		Update-Disk -Number $Number
		$p = Get-Partition -DiskNumber $Number |
			Where-Object { $_.Type -ne 'Reserved' }
		[pscustomobject]@{
			Style     = (Get-Disk -Number $Number).PartitionStyle
			Partition = $p | Select-Object Offset, Size, IsActive, MbrType, GptType
			HasVolume = $null -ne ($p | Get-Volume -ErrorAction SilentlyContinue)
		}
	}
	$layout = $null
	if (Wait-Job $job -Timeout $TimeoutSec) {
		$layout = Receive-Job $job
	}
	Remove-Job $job -Force
	Test-Result "Windows lists the partitions of the disk within $TimeoutSec s" ($null -ne $layout)
	return $layout
}

# Detach and attach the VHD again, as one unplugs and plugs back a drive
# after f3fix, so Windows sets up the volumes of the new partition table
# from scratch. Return the number of the disk, which may change.
function Restart-TestVhd {
	$detachError = [F3VirtDisk]::Detach($Vhd)
	if ($detachError) {
		throw "cannot detach $Vhd`: $(([ComponentModel.Win32Exception][int]$detachError).Message)"
	}
	$script:attached = $false
	Invoke-DiskPart @("select vdisk file=`"$Vhd`"", 'attach vdisk')
	$script:attached = $true
	return (Get-DiskImage -ImagePath $Vhd | Get-Disk).Number
}

# Run f3fix, plug the VHD back, and return the new layout of the disk.
function Invoke-F3Fix([string[]]$Arguments) {
	$out = Invoke-F3 'f3fix' 0 ($Arguments + $script:dev)
	$script:fixOut = $out
	Test-Result 'f3fix explains how to show the new partition' ($out -match 'unplug the drive and plug it back in')
	$script:number = Restart-TestVhd
	$script:dev = "\\.\PhysicalDrive$script:number"
	Write-Log "Plugged the VHD back as $script:dev"
	$layout = Get-TestLayout $script:number
	Test-Result 'Windows sets up a volume on the new partition' ($layout.HasVolume)
	return $layout
}

$attached = $false
try {
	Write-Log "Creating a $SizeMB MB VHD at $Vhd"
	Invoke-DiskPart @(
		"create vdisk file=`"$Vhd`" maximum=$SizeMB type=expandable",
		"select vdisk file=`"$Vhd`"",
		"attach vdisk")
	$attached = $true

	$disk = Get-DiskImage -ImagePath $Vhd | Get-Disk
	$number = $disk.Number
	$dev = "\\.\PhysicalDrive$number"
	Write-Log "The VHD is $dev"

	Initialize-Disk -Number $number -PartitionStyle MBR

	# f3write, f3read and f3speed on an exFAT volume that fills the VHD,
	# smaller than one f3write file.
	$part = New-Partition -DiskNumber $number -UseMaximumSize
	Format-Volume -Partition $part -FileSystem exFAT -Confirm:$false | Out-Null
	$letter = Get-TestLetter $number $part.PartitionNumber
	$root = "${letter}:\"
	Write-Log "Volume ${letter}: is exFAT"

	$out = Invoke-F3 'f3write' 0 @('--machine-readable', $root)
	$files = @(Get-ChildItem -Path $root -Filter '*.h2w')
	Test-Result 'f3write writes one short file' (
		$files.Count -eq 1 -and $files[0].Length -lt 1GB)
	Test-Result 'f3write reports a full drive' (
		$out -match '(?m)^@f3 result bytes=\d+ rate=\d+ first=1 last=1 full=1$')

	$before = Get-DiskReadBytes $number
	$out = Invoke-F3 'f3read' 0 @('--machine-readable', $root)
	$after = Get-DiskReadBytes $number
	Test-Result 'f3read reads the file complete, with 0 bad sectors' (
		$out -match '(?m)^@f3 result ok=\d+ bad=0 changed=0 overwritten=0 bytes=\d+ rate=\d+ complete=1$')
	$read = 0
	if ($out -match '(?m)^@f3 result .* bytes=(\d+) ') {
		$read = [uint64]$Matches[1]
	}
	Test-ReadFromDisk 'f3read' $read $before $after
	Remove-Item -Path (Join-Path $root '*.h2w') -Force

	$before = Get-DiskReadBytes $number
	$out = Invoke-F3 'f3speed' 0 @('--machine-readable', '--size=64MiB',
		'--random-time=0', $root)
	$after = Get-DiskReadBytes $number
	Test-Result 'f3speed reads back every block' (
		$out -match '(?m)^@f3 result step=all mismatch=0$')
	Test-ReadFromDisk "f3speed's read step" (64 * 1MB) $before $after
	Test-Result 'f3speed deletes its file' (
		-not (Test-Path (Join-Path $root 'f3speed.tmp')))

	Remove-Partition -DiskNumber $number -PartitionNumber $part.PartitionNumber `
		-Confirm:$false

	# A volume with a drive letter, so the programs have to lock and
	# dismount it, and a file to check that f3probe restores the data.
	# The partition has the extents that f3fix writes below, so the
	# volumes of f3fix's partitions find this file system, and Explorer
	# does not offer to format them. For the same reason, format before
	# assigning a letter.
	$part = New-Partition -DiskNumber $number -Offset (2048 * 512) `
		-Size ((100000 - 2048 + 1) * 512)
	Format-Volume -Partition $part -FileSystem FAT32 -Confirm:$false | Out-Null
	$letter = Get-TestLetter $number $part.PartitionNumber
	$canary = "${letter}:\canary.txt"
	$canaryText = "F3 canary $(Get-Random)"
	Set-Content -Path $canary -Value $canaryText -Encoding ASCII
	Write-Log "Volume ${letter}: holds $canary"

	# A volume is not a disk.
	$out = Invoke-F3 'f3probe' 1 @("${letter}:")
	Test-Result 'f3probe explains that a volume is not a disk' ($out -match [regex]::Escape($dev))

	# Default mode of f3probe restores the blocks it writes.
	$out = Invoke-F3 'f3probe' 0 @('--time-ops', '--machine-readable', $dev)
	Test-Result 'f3probe finds the VHD good' ($out -match 'is the real thing')
	Test-Result 'f3probe sends verdict good' (
		$out -match '(?m)^@f3 result verdict=good .* unrestored=0$')
	Test-Result 'f3probe keeps the files of the drive' (
		(Test-Path $canary) -and ((Get-Content $canary) -eq $canaryText))

	# Same as the test of Linux; it overwrites the partition table.
	$out = Invoke-F3 'f3brew' 0 @('--reset-type=2', '-h', '0', '-e', '4',
		'--machine-readable', $dev)
	Test-Result 'f3brew sends its result' (
		$out -match '(?m)^@f3 result good=5 bad=0 changed=0 overwritten=0 first-good=0 last-good=4$')

	# f3fix with a MBR.
	$l = Invoke-F3Fix @('--first-sec=2048', '--last-sec=100000')
	$p = $l.Partition
	Test-Result 'f3fix writes a MBR' ($l.Style -eq 'MBR')
	Test-Result 'f3fix places the MBR partition' (
		$p.Offset -eq 2048 * 512 -and $p.Size -eq (100000 - 2048 + 1) * 512)
	Test-Result 'f3fix marks the MBR partition for boot' ($p.IsActive)
	Test-Result 'f3fix sets type FAT32 (LBA)' ($p.MbrType -eq 0x0C)

	# f3fix with a GPT.
	$l = Invoke-F3Fix @('--disk-type=gpt', '--fs-type=ntfs', '--no-boot',
		'--first-sec=2048', '--last-sec=100000')
	$p = $l.Partition
	Test-Result 'f3fix writes a GPT' ($l.Style -eq 'GPT')
	Test-Result 'f3fix places the GPT partition' (
		$p.Offset -eq 2048 * 512 -and $p.Size -eq (100000 - 2048 + 1) * 512)
	Test-Result 'f3fix sets type basic data' (
		$p.GptType -eq '{ebd0a0a2-b9e5-4433-87c0-68b6b72699c7}')

	# f3fix replacing a GPT with a MBR. Unless f3fix erases every copy
	# of the GPT first, Windows leaves the volume of the new partition
	# offline, even after the VHD is plugged back.
	$l = Invoke-F3Fix @('--no-boot', '--first-sec=2048', '--last-sec=100000')
	$p = $l.Partition
	Test-Result 'f3fix replaces a GPT with a MBR' ($l.Style -eq 'MBR')
	Test-Result 'f3fix places the partition that replaces the GPT' (
		$p.Offset -eq 2048 * 512 -and $p.Size -eq (100000 - 2048 + 1) * 512)

	# f3fix's machine-readable lines.
	$l = Invoke-F3Fix @('--machine-readable', '--fs-type=exfat', '--no-boot',
		'--first-sec=2048', '--last-sec=100000')
	Test-Result 'f3fix sends step table' (
		$script:fixOut -match '(?m)^@f3 step id=table index=1 count=1$')
	Test-Result 'f3fix sends its result' (
		$script:fixOut -match '(?m)^@f3 result ok=1 table=msdos fs=exfat first=2048 last=100000 replug=1$')
	Test-Result 'f3fix sets type exFAT' ($l.Partition.MbrType -eq 0x07)

	# The partition must fit in the drive.
	Invoke-F3 'f3fix' 1 @("--last-sec=$($SizeMB * 2048)", $dev) | Out-Null
} catch {
	Write-Log "ERROR: $_"
	$Failures++
} finally {
	if ($attached) {
		$detachError = [F3VirtDisk]::Detach($Vhd)
		if ($detachError) {
			Write-Log "ERROR: cannot detach $Vhd`: $(([ComponentModel.Win32Exception][int]$detachError).Message)"
			$Failures++
		}
	}
	Remove-Item $Vhd -Force -ErrorAction SilentlyContinue
	if (Test-Path $Vhd) {
		Write-Log "WARNING: $Vhd is left behind; detach it in Disk Management and delete it"
	}
}

Write-Log ""
if ($Failures) {
	Write-Log "$Failures check(s) failed; the log is $Log"
	exit 1
}
Write-Log "All checks passed; the log is $Log"
