# Gera app.ico (16 a 256 px) a partir do desenho de app-icon.svg, usando System.Drawing.
# Uso: powershell -NoProfile -File make_icon.ps1
Add-Type -AssemblyName System.Drawing
$dir = Split-Path -Parent $MyInvocation.MyCommand.Path
$sizes = 16, 20, 24, 32, 40, 48, 64, 128, 256

function RoundPath([double]$x, [double]$y, [double]$w, [double]$h, [double]$r) {
    $p = New-Object Drawing.Drawing2D.GraphicsPath
    $d = [Math]::Min(2 * $r, [Math]::Min($w, $h))
    $p.AddArc([single]$x, [single]$y, [single]$d, [single]$d, 180, 90)
    $p.AddArc([single]($x + $w - $d), [single]$y, [single]$d, [single]$d, 270, 90)
    $p.AddArc([single]($x + $w - $d), [single]($y + $h - $d), [single]$d, [single]$d, 0, 90)
    $p.AddArc([single]$x, [single]($y + $h - $d), [single]$d, [single]$d, 90, 90)
    $p.CloseFigure()
    return $p
}

$pngs = @()
foreach ($s in $sizes) {
    $bmp = New-Object Drawing.Bitmap $s, $s, ([Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'; $g.PixelOffsetMode = 'HighQuality'; $g.Clear([Drawing.Color]::Transparent)
    $k = $s / 100.0
    $black = [Drawing.Color]::FromArgb(0x11, 0x11, 0x11)
    $blue = [Drawing.Color]::White   # desenho todo em branco (nomes antigos mantidos)
    $coral = [Drawing.Color]::White
    # fundo claro arredondado
    $bg = RoundPath 0 0 $s $s (24 * $k)
    $g.FillPath((New-Object Drawing.SolidBrush ($black)), $bg)
    # tela
    $screen = RoundPath (19 * $k) (22 * $k) (62 * $k) (44 * $k) (9 * $k)
    $g.DrawPath((New-Object Drawing.Pen $blue, ([single](6.375 * $k))), $screen)
    # play (triângulo com cantos arredondados)
    $pts = [Drawing.PointF[]]@(
        (New-Object Drawing.PointF ([single](44 * $k)), ([single](34.5 * $k))),
        (New-Object Drawing.PointF ([single](59 * $k)), ([single](44 * $k))),
        (New-Object Drawing.PointF ([single](44 * $k)), ([single](53.5 * $k))))
    $g.FillPolygon((New-Object Drawing.SolidBrush $coral), $pts)
    $tri = New-Object Drawing.Pen $coral, ([single](3 * $k))
    $tri.LineJoin = 'Round'
    $g.DrawPolygon($tri, $pts)
    # linha do tempo
    $line = New-Object Drawing.Pen $blue, ([single](6 * $k))
    $line.StartCap = 'Round'; $line.EndCap = 'Round'
    $g.DrawLine($line, [single](27 * $k), [single](80 * $k), [single](73 * $k), [single](80 * $k))
    # cursor de reprodução
    $gap = New-Object Drawing.Pen $black, ([single](9 * $k))   # contorno preto: separa o cursor da linha
    $gap.StartCap = 'Round'; $gap.EndCap = 'Round'
    $g.DrawLine($gap, [single](58 * $k), [single](72.5 * $k), [single](58 * $k), [single](87.5 * $k))
    $ph = New-Object Drawing.Pen $coral, ([single](4.5 * $k))
    $ph.StartCap = 'Round'; $ph.EndCap = 'Round'
    $g.DrawLine($ph, [single](58 * $k), [single](72.5 * $k), [single](58 * $k), [single](87.5 * $k))
    $g.Dispose()
    $ms = New-Object IO.MemoryStream; $bmp.Save($ms, [Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
    $pngs += , $ms.ToArray()
}
$big = [Drawing.Image]::FromStream((New-Object IO.MemoryStream (, $pngs[-1])))
$big.Save((Join-Path $dir 'app-icon-256.png')); $big.Dispose()

# ICO com imagens PNG (aceito pelo Windows Vista em diante)
$out = New-Object IO.MemoryStream; $w = New-Object IO.BinaryWriter $out
$w.Write([uint16]0); $w.Write([uint16]1); $w.Write([uint16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $s = $sizes[$i]; $len = $pngs[$i].Length
    $w.Write([byte]($s % 256)); $w.Write([byte]($s % 256)); $w.Write([byte]0); $w.Write([byte]0)
    $w.Write([uint16]1); $w.Write([uint16]32); $w.Write([uint32]$len); $w.Write([uint32]$offset)
    $offset += $len
}
foreach ($p in $pngs) { $w.Write($p) }
$w.Flush(); [IO.File]::WriteAllBytes((Join-Path $dir 'app.ico'), $out.ToArray())
"app.ico gerado ($($sizes -join ', ') px)"
