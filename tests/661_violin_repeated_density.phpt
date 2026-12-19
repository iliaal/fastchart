--TEST--
ViolinPlot retains unequal mode weights for repeated full and strided samples
--EXTENSIONS--
fastchart
--FILE--
<?php
foreach ([769, 2049, 8192] as $n) {
    $values = array_fill(0, $n, 20);
    for ($i = 0; $i < $n; $i += 4) {
        $values[$i] = 80;
    }
    $svg = (new FastChart\ViolinPlot(480, 320))->setGroups([
        ['values' => $values, 'color' => 0x123456],
    ])->renderSvg();
    preg_match('/<polygon[^>]*points="([^"]+)"[^>]*fill="#123456"/', $svg, $m);
    $points = preg_split('/\s+/', trim($m[1] ?? ''));
    $x = array_map(static fn($p) => (int) explode(',', $p)[0], $points);
    $low = ($x[0] ?? 0) - ($x[95] ?? 0);
    $high = ($x[47] ?? 0) - ($x[48] ?? 0);
    echo "$n ", count($x) === 96 && $low > 300 && $high > 113 && $high < 129
        ? 'preserved' : "incorrect ($low, $high)", "\n";
}
?>
--EXPECT--
769 preserved
2049 preserved
8192 preserved
