--TEST--
MarimekkoChart: variable-width stacked columns
--EXTENSIONS--
fastchart
simplexml
--FILE--
<?php

$svg = (new FastChart\MarimekkoChart(600, 400))
    ->setColumns([
        ['label' => 'Q1', 'segments' => [
            ['label' => 'Hardware', 'value' => 30],
            ['label' => 'Services', 'value' => 20],
            ['label' => 'Other',    'value' => 10],
        ]],
        ['label' => 'Q2', 'segments' => [
            ['label' => 'Hardware', 'value' => 40],
            ['label' => 'Services', 'value' => 20],
        ]],
        ['label' => 'Q3', 'segments' => [
            ['label' => 'Hardware', 'value' => 10],
            ['label' => 'Services', 'value' => 30],
            ['label' => 'Other',    'value' => 5],
        ]],
    ])
    ->renderSvg();

/* 8 segment rects × 2 (fill + border) + bg rect = 17. */
echo "rects_ge_15: ", (substr_count($svg, '<rect') >= 15 ? "yes" : "no"), "\n";
echo "well_formed_xml: ",
    (simplexml_load_string($svg, null, LIBXML_NOERROR | LIBXML_NOWARNING)
        !== false ? "yes" : "no"), "\n";

/* Empty columns throws. */
try {
    (new FastChart\MarimekkoChart(400, 300))->renderSvg();
    echo "empty_accepted: REGRESSION\n";
} catch (\Throwable $e) {
    echo "empty_rejected: ok\n";
}

/* Column with no positive segments is silently dropped. */
$svg2 = (new FastChart\MarimekkoChart(400, 300))
    ->setColumns([
        ['label' => 'Empty', 'segments' => [['value' => 0]]],
        ['label' => 'Real',  'segments' => [['value' => 1], ['value' => 2]]],
    ])
    ->renderSvg();
echo "empty_col_dropped: ", (strlen($svg2) > 100 ? "yes" : "no"), "\n";

/* Exercise both rounded-away edges in a caller-owned plot. The same
 * small records at the near edges must still get their original pixel. */
foreach ([false, true] as $leading) {
    $main = ['segments' => [
        ['value' => 1000000, 'color' => 0x12AB56],
        ['value' => 1, 'color' => 0x3456AB],
    ]];
    $narrow = ['segments' => [['value' => 1, 'color' => 0xAB1234]]];
    if ($leading) {
        $main['segments'] = array_reverse($main['segments']);
    }
    $chart = (new FastChart\MarimekkoChart(320, 220))->setPlotRect(48, 38, 244, 164)
        ->setColumns($leading ? [$narrow, $main] : [$main, $narrow]);
    $svg = simplexml_load_string($chart->renderSvg());
    $rects = [];
    foreach ($svg->xpath('//*[local-name()="rect"]') as $rect) {
        $color = (string) $rect['fill'];
        if ($color !== 'none') {
            $rects[$color][] = [(int) $rect['x'], (int) $rect['y'], (int) $rect['width'], (int) $rect['height']];
        }
    }
    $side = $leading ? 'near' : 'far';
    echo "$side fills: ", count($rects), "\n";
    echo "$side narrow: ", json_encode($rects['#AB1234'] ?? []), "\n";
    echo "$side thin: ", json_encode($rects['#3456AB'] ?? []), "\n";
    echo "$side main: ", json_encode($rects['#12AB56'] ?? []), "\n";
}

echo "ok\n";
?>
--EXPECT--
rects_ge_15: yes
well_formed_xml: yes
empty_rejected: ok
empty_col_dropped: yes
far fills: 3
far narrow: [[243,38,1,126]]
far thin: [[49,163,194,1]]
far main: [[49,38,194,126]]
near fills: 3
near narrow: [[48,38,1,126]]
near thin: [[49,38,194,1]]
near main: [[49,38,194,126]]
ok
