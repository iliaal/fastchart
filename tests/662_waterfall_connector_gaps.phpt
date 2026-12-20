--TEST--
Waterfall connectors stay between bars in tight and roomy plots
--EXTENSIONS--
fastchart
--FILE--
<?php
$bars = [
    ['label' => 'Opening', 'value' => 100, 'kind' => 'total'],
    ['label' => 'Returns', 'value' => -15],
    ['label' => 'Sales', 'value' => 25],
    ['label' => 'Subtotal', 'value' => -30, 'kind' => 'total'],
    ['label' => 'Adjustments', 'value' => 10],
    ['label' => 'Freight', 'value' => -5],
    ['label' => 'Unchanged', 'value' => 0],
    ['label' => 'Closing', 'value' => 45, 'kind' => 'total'],
];
foreach ([8, 12, 16, 40] as $span) {
    $svg = (new FastChart\Waterfall(300, 220))
        ->setPlotRect(31, 20, 31 + $span, 190)
        ->setXAxisVisible(false)
        ->setYAxisVisible(false)
        ->setGridColor(0xABCDEF)
        ->setRiseColor(0x112233)
        ->setFallColor(0x223344)
        ->setTotalColor(0x334455)
        ->setBars($bars)
        ->renderSvg();
    preg_match_all('/<rect x="(\d+)" y="(\d+)" width="(\d+)" height="(\d+)" fill="#(?:112233|223344|334455)"\/>/i', $svg, $rects, PREG_SET_ORDER);
    preg_match_all('/<line x1="(\d+)" y1="(\d+)" x2="(\d+)" y2="(\d+)" stroke="#abcdef"\/>/i', $svg, $lines, PREG_SET_ORDER);
    if (count($rects) !== count($bars)) {
        echo "$span: missing bars\n";
        continue;
    }
    $expected = [];
    foreach (array_slice($rects, 0, -1) as $i => $r) {
        $start = (int) $r[1] + (int) $r[3];
        $end = (int) $rects[$i + 1][1] - 1;
        if ($start <= $end) {
            $y = (int) $r[2] + ($bars[$i]['value'] < 0 ? (int) $r[4] - 1 : 0);
            $expected[] = [$start, $y, $end, $y];
        }
    }
    $actual = array_map(
        static fn(array $line): array => array_map('intval', array_slice($line, 1)),
        $lines,
    );
    echo "$span: ", $actual === $expected ? 'aligned ' . count($actual) : 'misaligned', "\n";
}
?>
--EXPECT--
8: aligned 0
12: aligned 4
16: aligned 7
40: aligned 7
