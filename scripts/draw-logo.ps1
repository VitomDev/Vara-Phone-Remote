# Draws assets/vara.png (256 px) and assets/vara.ico (16 to 256 px) with
# Windows' own GDI+: a white pointer sending waves, on an orange gradient.

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$assets = Join-Path (Split-Path -Parent $PSScriptRoot) 'assets'

function New-Logo([int]$size) {
    $n = 1024.0
    $bitmap = New-Object System.Drawing.Bitmap $size, $size, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bitmap)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $g.ScaleTransform($size / $n, $size / $n)

    # Rounded square with a diagonal gradient.
    $r = 230.0
    $square = New-Object System.Drawing.Drawing2D.GraphicsPath
    $square.AddArc(0, 0, 2 * $r, 2 * $r, 180, 90)
    $square.AddArc($n - 2 * $r, 0, 2 * $r, 2 * $r, 270, 90)
    $square.AddArc($n - 2 * $r, $n - 2 * $r, 2 * $r, 2 * $r, 0, 90)
    $square.AddArc(0, $n - 2 * $r, 2 * $r, 2 * $r, 90, 90)
    $square.CloseFigure()
    $gradient = New-Object System.Drawing.Drawing2D.LinearGradientBrush (New-Object System.Drawing.PointF 0, 0), (New-Object System.Drawing.PointF $n, $n), ([System.Drawing.Color]::FromArgb(255, 255, 154, 60)), ([System.Drawing.Color]::FromArgb(255, 232, 69, 60))
    $g.FillPath($gradient, $square)

    $white = [System.Drawing.Color]::White
    # The pointer, its tip at (tx, ty).
    $tx = 352.0; $ty = 446.0; $k = 22.0
    $shape = @(@(0, 0), @(0, 17), @(4.4, 13), @(7.4, 19.4), @(10.1, 18.2), @(7.2, 12), @(12.6, 12))
    $points = foreach ($p in $shape) { New-Object System.Drawing.PointF ($tx + $p[0] * $k), ($ty + $p[1] * $k) }
    $arrow = New-Object System.Drawing.Drawing2D.GraphicsPath
    $arrow.AddPolygon([System.Drawing.PointF[]]$points)
    $g.FillPath((New-Object System.Drawing.SolidBrush $white), $arrow)
    $edge = New-Object System.Drawing.Pen $white, 34
    $edge.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
    $g.DrawPath($edge, $arrow)

    # Two waves leaving the tip, up and to the right.
    $wave = New-Object System.Drawing.Pen $white, 58
    $wave.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
    $wave.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
    foreach ($radius in @(185.0, 310.0)) {
        $g.DrawArc($wave, $tx - $radius, $ty - $radius, 2 * $radius, 2 * $radius, 283, 64)
    }
    $g.Dispose()
    return $bitmap
}

function Get-PngBytes($bitmap) {
    $stream = New-Object System.IO.MemoryStream
    $bitmap.Save($stream, [System.Drawing.Imaging.ImageFormat]::Png)
    return , $stream.ToArray()
}

$big = New-Logo 256
$big.Save((Join-Path $assets 'vara.png'), [System.Drawing.Imaging.ImageFormat]::Png)

# An .ico of PNG images, each drawn at its own size so small ones stay sharp.
$sizes = 16, 20, 24, 32, 40, 48, 64, 256
$images = foreach ($size in $sizes) { , (Get-PngBytes (New-Logo $size)) }
$out = New-Object System.IO.MemoryStream
$writer = New-Object System.IO.BinaryWriter $out
$writer.Write([UInt16]0); $writer.Write([UInt16]1); $writer.Write([UInt16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $dimension = if ($sizes[$i] -ge 256) { 0 } else { $sizes[$i] }
    $writer.Write([byte]$dimension); $writer.Write([byte]$dimension)
    $writer.Write([byte]0); $writer.Write([byte]0)
    $writer.Write([UInt16]1); $writer.Write([UInt16]32)
    $writer.Write([UInt32]$images[$i].Length); $writer.Write([UInt32]$offset)
    $offset += $images[$i].Length
}
foreach ($image in $images) { $writer.Write([byte[]]$image) }
$writer.Flush()
[System.IO.File]::WriteAllBytes((Join-Path $assets 'vara.ico'), $out.ToArray())
Write-Host "Wrote vara.png and vara.ico"
