# crystal++ 鈥?generate the application icon (multi-resolution .ico with PNG frames).
param(
    [string]$OutFile = "$PSScriptRoot\..\resources\app.ico"
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

function New-GemBitmap([int]$size) {
    $bmp = New-Object System.Drawing.Bitmap($size, $size, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.Clear([System.Drawing.Color]::Transparent)

    $s = [float]$size
    $pad = $s * 0.045
    $rect = New-Object System.Drawing.RectangleF($pad, $pad, ($s - 2 * $pad), ($s - 2 * $pad))

    # Dark rounded-square plate with a vertical gradient.
    $path = New-Object System.Drawing.Drawing2D.GraphicsPath
    $r = $rect.Width * 0.24
    $path.AddArc($rect.X, $rect.Y, 2 * $r, 2 * $r, 180, 90)
    $path.AddArc($rect.Right - 2 * $r, $rect.Y, 2 * $r, 2 * $r, 270, 90)
    $path.AddArc($rect.Right - 2 * $r, $rect.Bottom - 2 * $r, 2 * $r, 2 * $r, 0, 90)
    $path.AddArc($rect.X, $rect.Bottom - 2 * $r, 2 * $r, 2 * $r, 90, 90)
    $path.CloseFigure()
    $plateBrush = New-Object System.Drawing.Drawing2D.LinearGradientBrush(
        $rect, [System.Drawing.Color]::FromArgb(255, 17, 26, 38), [System.Drawing.Color]::FromArgb(255, 6, 10, 16), 90.0)
    $g.FillPath($plateBrush, $path)
    $edgePen = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(120, 90, 220, 255), [Math]::Max(1.0, $s * 0.008))
    $g.DrawPath($edgePen, $path)

    # Gem geometry: a hexagonal brilliant seen from the side, centred.
    $cx = $s * 0.5
    $cy = $s * 0.52
    $rw = $s * 0.235
    $tableY = $cy - $s * 0.185
    $girdleY = $cy - $s * 0.02
    $culetY = $cy + $s * 0.215
    $tableW = $rw * 0.55
    $girdleW = $rw
    $culetW = $rw * 0.18

    $pts = @(
        (New-Object System.Drawing.PointF(($cx - $tableW), $tableY)),      # 0 table left
        (New-Object System.Drawing.PointF(($cx + $tableW), $tableY)),      # 1 table right
        (New-Object System.Drawing.PointF(($cx + $girdleW), $girdleY)),    # 2 girdle right
        (New-Object System.Drawing.PointF(($cx + $culetW), $culetY)),      # 3 culet right
        (New-Object System.Drawing.PointF(($cx - $culetW), $culetY)),      # 4 culet left
        (New-Object System.Drawing.PointF(($cx - $girdleW), $girdleY))     # 5 girdle left
    )

    # Facet colours, cyan 鈫?emerald 鈫?deep teal.
    $facets = @(
        @{ P = @(0, 1, 2, 5); A = 150; B = 235 },
        @{ P = @(0, 5, 4);    A = 120; B = 200 },
        @{ P = @(0, 4, 3, 1); A = 95;  B = 185 },
        @{ P = @(1, 3, 2);    A = 200; B = 255 }
    )
    $colors = @(
        @([System.Drawing.Color]::FromArgb(255, 120, 245, 235), [System.Drawing.Color]::FromArgb(255, 24, 152, 176)),
        @([System.Drawing.Color]::FromArgb(255, 60, 210, 190), [System.Drawing.Color]::FromArgb(255, 12, 96, 128)),
        @([System.Drawing.Color]::FromArgb(255, 30, 180, 200), [System.Drawing.Color]::FromArgb(255, 8, 62, 96)),
        @([System.Drawing.Color]::FromArgb(255, 170, 255, 240), [System.Drawing.Color]::FromArgb(255, 40, 190, 190))
    )
    for ($i = 0; $i -lt $facets.Count; $i++) {
        $poly = @()
        foreach ($idx in $facets[$i].P) { $poly += $pts[$idx] }
        $brush = [System.Drawing.Drawing2D.LinearGradientBrush]::new(
            [System.Drawing.RectangleF]$rect, [System.Drawing.Color]$colors[$i][0],
            [System.Drawing.Color]$colors[$i][1], [single](35.0 + $i * 22.0))
        $g.FillPolygon($brush, [System.Drawing.PointF[]]$poly)
        $brush.Dispose()
    }

    # Outline and girdle sparkle.
    $gemPen = New-Object System.Drawing.Pen([System.Drawing.Color]::FromArgb(230, 205, 255, 250), [Math]::Max(1.0, $s * 0.012))
    $g.DrawPolygon($gemPen, [System.Drawing.PointF[]]@($pts[0], $pts[1], $pts[2], $pts[3], $pts[4], $pts[5]))
    $g.DrawLine($gemPen, $pts[0], $pts[5])
    $g.DrawLine($gemPen, $pts[1], $pts[2])
    $glow = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 235, 255, 255))
    $glowSize = [Math]::Max(1.5, $s * 0.022)
    $g.FillEllipse($glow, $cx - $s * 0.075, $cy - $s * 0.105, $glowSize, $glowSize)

    # Subtle accent dot at the culet.
    $dot = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 99, 246, 210))
    $g.FillEllipse($dot, $cx - $s * 0.012, $culetY - $s * 0.012, $s * 0.024, $s * 0.024)

    $g.Dispose()
    return $bmp
}

$sizes = @(256, 128, 64, 48, 32, 24, 16)
$pngs = @()
foreach ($size in $sizes) {
    $bmp = New-GemBitmap $size
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    $pngs += , ($ms.ToArray())
    $bmp.Dispose()
    $ms.Dispose()
}

$out = New-Object System.IO.MemoryStream
$writer = New-Object System.IO.BinaryWriter($out)
$writer.Write([UInt16]0)               # reserved
$writer.Write([UInt16]1)               # icon
$writer.Write([UInt16]$sizes.Count)    # image count

$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $size = $sizes[$i]
    $dim = if ($size -ge 256) { 0 } else { $size }
    $writer.Write([Byte]$dim)           # width
    $writer.Write([Byte]$dim)           # height
    $writer.Write([Byte]0)              # palette count
    $writer.Write([Byte]0)              # reserved
    $writer.Write([UInt16]1)            # color planes
    $writer.Write([UInt16]32)           # bpp
    $writer.Write([UInt32]$pngs[$i].Length)
    $writer.Write([UInt32]$offset)
    $offset += $pngs[$i].Length
}
foreach ($png in $pngs) { $writer.Write($png) }
$writer.Flush()

$outPath = [System.IO.Path]::GetFullPath($OutFile)
New-Item -ItemType Directory -Force -Path (Split-Path $outPath) | Out-Null
[System.IO.File]::WriteAllBytes($outPath, $out.ToArray())
$writer.Dispose(); $out.Dispose()
Write-Host "icon written: $outPath ($($sizes.Count) frames)"

