# Gera icone (48x48), banner (256x128) e o som mudo exigido pelo banner.
Add-Type -AssemblyName System.Drawing
$here  = Split-Path -Parent $MyInvocation.MyCommand.Path
$paper = [System.Drawing.Color]::FromArgb(232, 228, 220)
$ink   = [System.Drawing.Color]::FromArgb(38, 36, 34)
$acc   = [System.Drawing.Color]::FromArgb(210, 98, 46)

function Draw-Mark($g, $x, $y, $s) {
    # um traco com dois nos: o que o app faz
    $pen = New-Object System.Drawing.Pen $ink, ($s * 0.09)
    $pen.StartCap = 'Round'; $pen.EndCap = 'Round'
    $g.DrawBezier($pen, [single]($x + $s * 0.18), [single]($y + $s * 0.74), [single]($x + $s * 0.30), [single]($y + $s * 0.08),
                        [single]($x + $s * 0.62), [single]($y + $s * 0.92), [single]($x + $s * 0.82), [single]($y + $s * 0.26))
    $b = New-Object System.Drawing.SolidBrush $acc
    foreach ($p in @(@(0.18, 0.74), @(0.82, 0.26))) {
        $g.FillRectangle($b, [single]($x + $s * ($p[0] - 0.09)), [single]($y + $s * ($p[1] - 0.09)), [single]($s * 0.18), [single]($s * 0.18))
    }
    $pen.Dispose(); $b.Dispose()
}

function Save-Image($w, $h, $file, $paint) {
    $bmp = New-Object System.Drawing.Bitmap $w, $h
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'
    $g.TextRenderingHint = 'AntiAliasGridFit'
    $g.Clear($paper)
    & $paint $g
    $g.Dispose()
    $bmp.Save((Join-Path $here $file), [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
}

Save-Image 48 48 'icon.png' { param($g) Draw-Mark $g 0 0 48 }
Save-Image 256 128 'banner.png' {
    param($g)
    Draw-Mark $g 18 20 88
    $font = New-Object System.Drawing.Font 'Segoe UI', 30, ([System.Drawing.FontStyle]::Bold), ([System.Drawing.GraphicsUnit]::Pixel)
    $b = New-Object System.Drawing.SolidBrush $ink
    $g.DrawString('3dsilu', $font, $b, 118, 44)
    $font.Dispose(); $b.Dispose()
}

# WAV mudo: 0,1 s, 16 bits, estereo, 32 kHz
$data = 3200 * 4
$ms = New-Object System.IO.MemoryStream
$w = New-Object System.IO.BinaryWriter $ms
$w.Write([byte[]][char[]]'RIFF'); $w.Write([int](36 + $data)); $w.Write([byte[]][char[]]'WAVEfmt ')
$w.Write([int]16); $w.Write([int16]1); $w.Write([int16]2); $w.Write([int]32000); $w.Write([int]128000)
$w.Write([int16]4); $w.Write([int16]16); $w.Write([byte[]][char[]]'data'); $w.Write([int]$data)
$w.Write((New-Object byte[] $data))
[System.IO.File]::WriteAllBytes((Join-Path $here 'silencio.wav'), $ms.ToArray())
