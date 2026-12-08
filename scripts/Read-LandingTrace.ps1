# Read the delimited telemetry from a Shipping SaveGame produced by the prototype.
#Requires -Version 7.4
[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [string]$Save,
    [switch]$Raw
)

$ErrorActionPreference = 'Stop'
$bytes = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $Save).Path)
$source = [Text.Encoding]::UTF8.GetString($bytes)
$rowPattern = '(?:INIT|POD|BEACON|MARKER)\|[^\x00\r\n]+'
$rows = @([regex]::Matches($source, $rowPattern) | ForEach-Object Value)
if ($rows.Count -eq 0) {
    # Unreal writes FString properties as UTF-16 when a value contains a non-ASCII label.
    foreach ($offset in 0,1) {
        $source = [Text.Encoding]::Unicode.GetString($bytes, $offset, $bytes.Length - $offset)
        $rows = @([regex]::Matches($source, $rowPattern) | ForEach-Object Value)
        if ($rows.Count) { break }
    }
}
if ($Raw) { $rows; return }

foreach ($row in $rows) {
    $fields = $row -split '\|'
    switch ($fields[0]) {
        'INIT' {
            [pscustomobject]@{Kind=$fields[0];Local=[double]$fields[1];Server=[double]$fields[2];IsServer=$fields[3];Players=$fields[4]}
        }
        'BEACON' {
            [pscustomobject]@{Kind=$fields[0];Local=[double]$fields[1];Server=[double]$fields[2];Name=$fields[3];
                Target=$fields[4];Age=[double]$fields[5];LifeSpan=[double]$fields[6];TimeToLive=$fields[7]}
        }
        'MARKER' {
            [pscustomobject]@{Kind=$fields[0];Local=[double]$fields[1];Server=[double]$fields[2];Name=$fields[3];
                Position=$fields[4];Display=$fields[5];Attached=if($fields.Count -gt 6){[bool]::Parse($fields[6])};
                StockMask=if($fields.Count -gt 7){[bool]::Parse($fields[7])}}
        }
        'POD' {
            [pscustomobject]@{Kind=$fields[0];Local=[double]$fields[1];Server=[double]$fields[2];Name=$fields[3];
                State=$fields[4];Target=$fields[5];Position=$fields[6];DropTime=[double]$fields[7];
                Progress=[double]$fields[8];CurveEnd=[double]$fields[9];Delay=[double]$fields[10];Display=$fields[11];
                ProgressRate=if($fields.Count -gt 12){[double]$fields[12]}}
        }
    }
}
