F3 for Windows
==============

F3 (Fight Flash Fraud) checks whether a flash drive or memory card really
holds what its label says, and how fast it is.  This is a native Windows
port of `F3 <https://github.com/AltraMayor/f3>`__: an app, and the
command-line tools.

.. image:: doc/f3-windows-app.png
   :alt: The app after Check capacity found that a 64 GB drive holds only
         7.6 GB

Download
--------

The app and a zip of the command-line tools are on the
`releases page <https://github.com/adpys24-code/f3-windows/releases>`__, with
checksums in :code:`SHA256SUMS.txt`.  Windows SmartScreen may warn the first
time you run them.

Using the app
-------------

Run the app (it asks for administrator rights), pick a drive and an action,
and press Start.  The action's options are on the left, and the defaults
suit most drives.  *Show all drives* also lists internal and virtual disks.

Check capacity
  Quickly finds the drive's real capacity.  *Keep my files* (on) puts back
  every block it overwrites.  Also: use less memory, maximum read and write
  speeds, and timing and detail in the log.

Fill and verify
  Fills the free space with files and reads them back.  Options: the steps
  (write, read, or both), the folder, the range of files, maximum speeds,
  and deleting the test files at the end (on).

Speed test
  Measures read and write speeds.  Options: the folder, the test size
  (1 GiB) and block size (1 MiB) for large blocks, the seconds for each
  random 4 KiB part (30), 32 requests at once, and deleting the test file
  at the end (on).

Fix capacity
  Shrinks the drive to its real capacity and formats it.  Options: the
  partition table (MBR or GPT, as now), the file system (FAT32, or exFAT
  over 32 GiB), bootable, the first and last sectors (Check capacity fills
  in the last), and the format (on, quick, label FLASH).

Block test
  Writes and reads the drive block by block.  Options: the range of
  blocks, writing, reading, suggesting an f3fix command, the reset between
  writing and reading (it asks you to replug a USB drive), and maximum
  speeds.

Command-line tools
------------------

Run the tools from a terminal opened in the folder they were unzipped to.

f3write, f3read and f3speed take a folder on the drive and don't need
administrator rights::

    .\f3write.exe E:\
    .\f3read.exe E:\
    .\f3speed.exe E:\

f3probe, f3fix and f3brew take a whole disk, :code:`\\.\PhysicalDriveN`
(the PowerShell command :code:`Get-Disk` shows N), and need a terminal run
as administrator::

    .\f3probe.exe --destructive --time-ops \\.\PhysicalDrive2
    .\f3fix.exe --last-sec=16477878 \\.\PhysicalDrive2

.. warning:: :code:`--destructive` destroys the data on the drive.  f3fix
   writes a new partition table; format the new partition afterwards.

Each tool lists its options with :code:`--help`.

Build
-----

The build uses `MSYS2 <https://www.msys2.org/>`__, which brings the GCC
compiler to Windows.

1. Install MSYS2, then open "MSYS2 UCRT64" from the Start menu.
2. In that window, install the compiler with MSYS2's package manager,
   pacman::

       pacman -S --needed mingw-w64-ucrt-x86_64-gcc make

3. Go to this folder and build.  MSYS2 writes a Windows path such as
   :code:`C:\src\f3-windows` as :code:`/c/src/f3-windows`::

       cd /c/src/f3-windows
       make

The app and the tools are put in :code:`build`, and run without MSYS2.
For Linux, macOS and Docker, see
`F3's README <https://github.com/AltraMayor/f3#readme>`__.

License
-------

GPLv3, like F3.  See :code:`LICENSE`.
