--TEST--
Treemap lays out equal-weight cells in input order
--EXTENSIONS--
fastchart
--FILE--
<?php
function rectangles(array $items): array {
    $chart = (new FastChart\Treemap(1600, 1000))->setShowLabels(false)->setItems($items);
    $svg = $chart->renderSvg();
    preg_match_all('/<rect x="(\d+)" y="(\d+)" width="(\d+)" height="(\d+)" fill="#(214[0-9A-F]{3})"\/>/i',
        $svg, $found, PREG_SET_ORDER);
    $colors = [];
    foreach ($found as [, $x, $y, $w, $h, $color]) {
        $colors[hexdec($color)] = [$x, $y, $w, $h];
    }
    if (count($colors) !== count($items)) {
        throw new RuntimeException('missing coloured cells');
    }
    return $colors;
}

foreach ([1, 9, 256] as $n) {
    $items = [];
    for ($i = 0; $i < $n; $i++) {
        $items[] = ['value' => 1 + intdiv($i, 3), 'color' => 0x214000 + $i];
    }
    foreach ([$items, array_reverse($items)] as $input) {
        $sorted = $input;
        usort($sorted, static fn(array $a, array $b): int => $b['value'] <=> $a['value']);
        $actual = rectangles($input);
        $expected = rectangles($sorted);
        if (array_keys($actual) !== array_column($input, 'color')) {
            throw new RuntimeException('painting order changed');
        }
        ksort($actual);
        ksort($expected);
        if ($actual !== $expected) {
            throw new RuntimeException('layout differs from the stable descending reference');
        }
    }
}
echo "stable cell positions and paint order\n";
?>
--EXPECT--
stable cell positions and paint order
