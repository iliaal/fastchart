<?php
/* Warm SVG rendering benchmark for coordinate and glyph-path number output.
 *
 *   php -d extension=/absolute/path/fastchart.so bench/svg_numbers.php
 *
 * Prints one JSON line per case: kind, point count, median milliseconds per
 * render over FC_BENCH_ITERS (default 30) calls, and the output SHA-256.
 * FC_BENCH_CASE selects a case name such as "line-1000" or "large-canvas-1000".
 */
function fc_make(string $kind, int $n) {
  mt_srand(1234);
  if (str_starts_with($kind, 'stock')) {
    $rows=[]; $p=100.0;
    for($i=0;$i<$n;$i++){ $o=$p; $c=$o+mt_rand(-200,200)/100; $rows[]=[1700000000+$i*86400,$o,max($o,$c)+1,min($o,$c)-1,$c,1000+mt_rand(0,500)]; $p=$c; }
    $ch=(new FastChart\StockChart(1200,700))->setTitle('Stock prices')->setOhlcv($rows);
    if($kind==='stock') $ch->addMovingAverage(20)->addMovingAverage(50,FastChart\StockChart::MA_EMA)->addBollingerBands()->addRSI()->setVolumePane(true);
    return $ch;
  }
  if($kind==='scatter'){
    $pts=[]; for($i=0;$i<$n;$i++) $pts[]=[$i+mt_rand(0,100)/100,50+sin($i*.03)*30+mt_rand(0,1000)/100];
    return (new FastChart\ScatterChart(1200,700))->setTitle('Scatter')->setPoints($pts);
  }
  $series=[];
  $count=($kind==='dense')?8:1;
  if($kind==='dense')$n=min($n,2048);
  for($s=0;$s<$count;$s++){
    $d=[]; for($i=0;$i<$n;$i++) $d[]=50+sin($i*.05+$s)*30+mt_rand(0,1000)/100;
    $series[]=['name'=>"Series $s",'data'=>$d];
  }
  $cls=match($kind){'line','dense','labels'=>FastChart\LineChart::class,'area'=>FastChart\AreaChart::class,'bar', 'bartext'=>FastChart\BarChart::class};
  $ch=(new $cls(1200,700))->setTitle('Common chart')->setSeries($series);
  if($kind==='bartext'||$kind==='labels'){
    $l=[]; for($i=0;$i<$n;$i++) $l[]="Category $i";
    $ch->setCategoryLabels($l)->setShowValues(true);
  }
  return $ch;
}

$cases = [];
foreach (['line', 'area', 'bar', 'stockplain', 'stock'] as $kind) {
    $cases[] = [$kind . '-1000', $kind, 1000, false];
}
$cases[] = ['scatter-1000', 'scatter', 1000, false];
$cases[] = ['dense-2048', 'dense', 2048, false];
$cases[] = ['stock-4096', 'stock', 4096, false];
$cases[] = ['bartext-100', 'bartext', 100, false];
$cases[] = ['line-12', 'line', 12, false];
$cases[] = ['large-canvas-1000', 'stock', 1000, true];
$cases[] = ['large-canvas-text-100', 'bartext', 100, true];

$iters = (int)(getenv('FC_BENCH_ITERS') ?: 30);
if ($iters < 1) { fwrite(STDERR, "FC_BENCH_ITERS must be greater than zero\n"); exit(1); }
$only = getenv('FC_BENCH_CASE') ?: '';
foreach ($cases as [$name, $kind, $n, $large]) {
    if ($only !== '' && $only !== $name) continue;
    $ch = fc_make($kind, $n);
    if ($large) {
        $ch->setSize(16384, 16384);
        if ($kind === 'bartext') {
            $ch->setFontSize(200)->setTitle(str_repeat('Large canvas text ', 12));
        }
    }
    $out = $ch->renderSvg();
    $out = $ch->renderSvg();
    $t = [];
    for ($i = 0; $i < $iters; $i++) {
        $start = hrtime(true);
        $out = $ch->renderSvg();
        $t[] = (hrtime(true) - $start) / 1e6;
    }
    sort($t);
    $median = ($t[intdiv($iters - 1, 2)] + $t[intdiv($iters, 2)]) / 2;
    echo json_encode(['case' => $name, 'ms' => $median, 'sha256' => hash('sha256', $out)]), PHP_EOL;
    unset($ch, $out);
}
