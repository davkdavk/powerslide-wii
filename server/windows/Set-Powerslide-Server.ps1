# Puts your server's address into Powerslide Remake for Windows, whose own box for it can't be typed in on some PCs.
# Run by "Set Server.bat", in the folder with the game.
param([string]$Address)
$ErrorActionPreference = 'Stop'
$old = '78.47.85.155'  # the address that the game starts with
$latin = [Text.Encoding]::GetEncoding(28591)
if (-not $Address) { $Address = Read-Host 'Address of your server, such as 192.168.1.50' }
$Address = $Address.Trim()
if ($Address -notmatch '^\d{1,3}(\.\d{1,3}){3}$') { Write-Host "That is not an address of four numbers: $Address"; exit 1 }

foreach ($exe in Get-ChildItem -Path . -Filter *.exe) {
	$backup = $exe.FullName + '.original'
	# Always from the untouched copy, so that it can be run again for another address.
	$from = if (Test-Path -LiteralPath $backup) { $backup } else { $exe.FullName }
	$bytes = [IO.File]::ReadAllBytes($from)
	$at = $latin.GetString($bytes).IndexOf($old + [char]0, [StringComparison]::Ordinal)
	if ($at -lt 0) { continue }
	$room = $old.Length
	while ($bytes[$at + $room + 1] -eq 0 -and $room -lt 15) { $room++ }
	if ($Address.Length -gt $room) { Write-Host "Only addresses of up to $room characters fit in this version."; exit 1 }
	if ($from -ne $backup) { Copy-Item -LiteralPath $exe.FullName -Destination $backup }
	for ($i = 0; $i -lt $room; $i++) { $bytes[$at + $i] = if ($i -lt $Address.Length) { [byte][char]$Address[$i] } else { 0 } }
	[IO.File]::WriteAllBytes($exe.FullName, $bytes)
	Write-Host "Done: $($exe.Name) now starts with $Address"
	exit 0
}
Write-Host 'No Powerslide Remake found here. Put these two files in the folder with the game, and close the game first.'
exit 1
