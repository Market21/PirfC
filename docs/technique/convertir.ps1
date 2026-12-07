# Génère PirfC-Documentation-Technique.docx et .pdf depuis documentation.html.
# Usage : powershell -ExecutionPolicy Bypass -File convertir.ps1
$ErrorActionPreference = "Stop"
$src  = "C:\Users\march\PirfC\docs\technique\documentation.html"
$docx = "C:\Users\march\PirfC\docs\technique\PirfC-Documentation-Technique.docx"
$pdf  = "C:\Users\march\PirfC\docs\technique\PirfC-Documentation-Technique.pdf"

$word = New-Object -ComObject Word.Application
$word.Visible = $false
$word.DisplayAlerts = 0

try {
  $doc = $word.Documents.Open($src, $false, $true)

  # Incorporer les images (liées par défaut à l'ouverture d'un HTML).
  foreach ($shape in @($doc.InlineShapes)) {
    if ($shape.LinkFormat -ne $null) { $shape.LinkFormat.BreakLink() }
  }
  foreach ($shape in @($doc.Shapes)) {
    if ($shape.LinkFormat -ne $null) { $shape.LinkFormat.BreakLink() }
  }

  # Mise en page A4 portrait, marges 2 cm. Les dimensions sont posées
  # explicitement : l'import HTML laisse une largeur de page exotique
  # que PaperSize/Orientation ne corrigent pas seuls.
  $doc.PageSetup.PaperSize = 7          # wdPaperA4
  $doc.PageSetup.Orientation = 1       # wdOrientPortrait
  $doc.PageSetup.PageWidth = $word.CentimetersToPoints(21)
  $doc.PageSetup.PageHeight = $word.CentimetersToPoints(29.7)
  $doc.PageSetup.TopMargin = $word.CentimetersToPoints(2)
  $doc.PageSetup.BottomMargin = $word.CentimetersToPoints(2)
  $doc.PageSetup.LeftMargin = $word.CentimetersToPoints(2)
  $doc.PageSetup.RightMargin = $word.CentimetersToPoints(2)

  # Saut de page avant chaque titre de section (styles Heading 2 /
  # « Titre 2 » selon la langue de Word).
  $titres = 0
  foreach ($para in $doc.Paragraphs) {
    $nom = $para.Style.NameLocal
    if ($nom -eq "Heading 2" -or $nom -eq "Titre 2") {
      $para.Format.PageBreakBefore = $true
      $titres++
    }
  }
  Write-Output "Titres avec saut de page : $titres"

  # Adapter les schémas à la largeur utile (17 cm), proportions
  # calculées depuis les dimensions réelles des PNG (l'affectation
  # de Width seule ne respecte pas le ratio à l'import HTML).
  Add-Type -AssemblyName System.Drawing
  $images = @("architecture-globale.png", "organisation-modules.png",
              "trame-mcz.png", "regul-etats.png", "regul-chronologie.png")
  $i = 0
  foreach ($shape in @($doc.InlineShapes)) {
    if ($shape.Type -eq 3 -and $i -lt $images.Count) {  # wdInlineShapePicture
      $chemin = "C:\Users\march\PirfC\docs\technique\images\" + $images[$i]
      $img = [System.Drawing.Image]::FromFile($chemin)
      $ratio = $img.Height / $img.Width
      $img.Dispose()
      $shape.LockAspectRatio = 0           # msoFalse : dimensions explicites
      $shape.Width = $word.CentimetersToPoints(16.5)
      $shape.Height = $word.CentimetersToPoints(16.5 * $ratio)
      $shape.LockAspectRatio = -1          # msoTrue : ratio verrouillé ensuite
      $i++
    }
  }
  Write-Output "Images redimensionnees : $i"

  $doc.SaveAs2($docx, 16)               # wdFormatDocumentDefault (.docx)
  $doc.SaveAs2($pdf, 17)                # wdFormatPDF
  $pages = $doc.ComputeStatistics(2)    # wdStatisticPages
  $doc.Close($false)
  Write-Output "Orientation : portrait / A4, marges 2 cm"
  Write-Output "Pages : $pages"
  Write-Output "OK : $docx"
  Write-Output "OK : $pdf"
}
finally {
  $word.Quit()
  [System.Runtime.Interopservices.Marshal]::ReleaseComObject($word) | Out-Null
}
