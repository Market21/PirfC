$ErrorActionPreference = "Stop"
$src = "C:\Users\march\PirfC\docs\technique\documentation.html"
$docx = "C:\Users\march\PirfC\docs\technique\PirfC-Documentation-Technique.docx"
$pdf  = "C:\Users\march\PirfC\docs\technique\PirfC-Documentation-Technique.pdf"

$word = New-Object -ComObject Word.Application
$word.Visible = $false
$word.DisplayAlerts = 0

try {
  $doc = $word.Documents.Open($src, $false, $true)

  # Incorporer les images (liées par defaut a l'ouverture d'un HTML)
  foreach ($shape in @($doc.InlineShapes)) {
    if ($shape.LinkFormat -ne $null) { $shape.LinkFormat.BreakLink() }
  }
  foreach ($shape in @($doc.Shapes)) {
    if ($shape.LinkFormat -ne $null) { $shape.LinkFormat.BreakLink() }
  }

  # Mise en page A4 portrait, marges 2 cm
  $doc.PageSetup.PaperSize = 7
  $doc.PageSetup.Orientation = 1
  $doc.PageSetup.TopMargin = $word.CentimetersToPoints(2)
  $doc.PageSetup.BottomMargin = $word.CentimetersToPoints(2)
  $doc.PageSetup.LeftMargin = $word.CentimetersToPoints(2)
  $doc.PageSetup.RightMargin = $word.CentimetersToPoints(2)

  $doc.SaveAs2($docx, 16)
  $doc.SaveAs2($pdf, 17)
  $pages = $doc.ComputeStatistics(2)   # wdStatisticPages
  $doc.Close($false)
  Write-Output "Pages : $pages"
  Write-Output "OK : $docx"
  Write-Output "OK : $pdf"
}
finally {
  $word.Quit()
  [System.Runtime.Interopservices.Marshal]::ReleaseComObject($word) | Out-Null
}
