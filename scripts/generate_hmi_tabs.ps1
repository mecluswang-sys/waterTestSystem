Add-Type -AssemblyName System.Drawing
$ErrorActionPreference = 'Stop'

$outputDirectory = Join-Path (Split-Path $PSScriptRoot -Parent) 'PLC-HMI'
$scale = 4

function New-RoundedRectangle([float]$x, [float]$y, [float]$width, [float]$height, [float]$radius) {
    $path = [System.Drawing.Drawing2D.GraphicsPath]::new()
    $diameter = 2 * $radius
    $path.AddArc($x, $y, $diameter, $diameter, 180, 90)
    $path.AddArc($x + $width - $diameter, $y, $diameter, $diameter, 270, 90)
    $path.AddArc($x + $width - $diameter, $y + $height - $diameter, $diameter, $diameter, 0, 90)
    $path.AddArc($x, $y + $height - $diameter, $diameter, $diameter, 90, 90)
    $path.CloseFigure()
    return $path
}

function Write-TabImage([string]$name, [string[]]$colors, [string]$border, [string]$highlight) {
    $large = [System.Drawing.Bitmap]::new(160 * $scale, 60 * $scale, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $graphics = [System.Drawing.Graphics]::FromImage($large)
    $graphics.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $graphics.ScaleTransform($scale, $scale)
    $path = New-RoundedRectangle 2 2 156 56 9
    $rectangle = [System.Drawing.RectangleF]::new(2, 2, 156, 56)
    $brush = [System.Drawing.Drawing2D.LinearGradientBrush]::new($rectangle, [System.Drawing.Color]::Black, [System.Drawing.Color]::White, 90)
    $blend = [System.Drawing.Drawing2D.ColorBlend]::new()
    $blend.Positions = [single[]]@(0.0, 0.47, 0.50, 1.0)
    $blend.Colors = [System.Drawing.Color[]]@($colors | ForEach-Object { [System.Drawing.ColorTranslator]::FromHtml($_) })
    $brush.InterpolationColors = $blend
    $graphics.FillPath($brush, $path)
    $borderPen = [System.Drawing.Pen]::new([System.Drawing.ColorTranslator]::FromHtml($border), 1.5)
    $graphics.DrawPath($borderPen, $path)
    $highlightPen = [System.Drawing.Pen]::new([System.Drawing.ColorTranslator]::FromHtml($highlight), 0.6)
    $graphics.DrawLine($highlightPen, 13, 4, 147, 4)

    $image = [System.Drawing.Bitmap]::new(160, 60, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $resizer = [System.Drawing.Graphics]::FromImage($image)
    $resizer.CompositingMode = [System.Drawing.Drawing2D.CompositingMode]::SourceCopy
    $resizer.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $resizer.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $resizer.DrawImage($large, [System.Drawing.Rectangle]::new(0, 0, 160, 60))
    $image.Save((Join-Path $outputDirectory $name), [System.Drawing.Imaging.ImageFormat]::Png)
    $resizer.Dispose()
    $image.Dispose()
    $highlightPen.Dispose()
    $borderPen.Dispose()
    $brush.Dispose()
    $path.Dispose()
    $graphics.Dispose()
    $large.Dispose()
}

Write-TabImage 'tab_active_blue.png' @('#246A9D', '#145280', '#104970', '#092F50') '#45A4D0' '#80B8D1'
Write-TabImage 'tab_inactive_silver.png' @('#B9C5C9', '#8A9AA2', '#7F9099', '#586D79') '#D0D9DA' '#E3E8E8'