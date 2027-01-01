--TEST--
Pie labels follow variable-radius and exploded slices
--EXTENSIONS--
fastchart
--FILE--
<?php

/* [text => [x, y, font-size, anchor]] of a native-text SVG. */
function texts(FastChart\Chart $c): array {
    $svg = $c->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE)->renderSvg();
    preg_match_all('~<text x="([^"]+)" y="([^"]+)"[^>]*?font-size="([^"]+)"(?:[^>]*?text-anchor="(\w+)")?[^>]*>([^<]*)</text>~', $svg, $m, PREG_SET_ORDER);
    $out = [];
    foreach ($m as $t) $out[$t[5]] = [(float)$t[1], (float)$t[2], (float)$t[3], $t[4]];
    return $out;
}

function pie(array $slices): FastChart\PieChart {
    return (new FastChart\PieChart(600, 400))->setSlices($slices);
}
$t = texts(pie([['value' => 50, 'radius' => 100], ['value' => 50, 'radius' => 1]])
    ->setSliceLabelFormat('%.1f'));
preg_match_all('~font-size="[^"]+"[^>]*>50\.0<~', pie([['value' => 50], ['value' => 50]])
    ->setSliceLabelFormat('%.1f')->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE)->renderSvg(), $m);
/* Both labels share a key, so the later, smaller slice wins. */
$dist = abs($t['50.0'][0] - 300);
echo "small slice label inside it: ", $dist < 0.35 * 150 ? "yes" : "no ($dist)", "\n";

foreach (['INSIDE', 'OUTSIDE', 'RIGHT'] as $pos) {
    $mode = constant("FastChart\\Chart::LABEL_$pos");
    $plain = texts(pie(['a' => 25, 'b' => 75])->setSliceLabelPosition($mode))['25%'];
    $out = texts(pie(['a' => 25, 'b' => 75])->setSliceLabelPosition($mode)->setExplode([40]))['25%'];
    echo "$pos moves with exploded slice: ",
        $out[0] - $plain[0] == 28 && $out[1] - $plain[1] == -28 ? "yes" : "no", "\n";
}

?>
--EXPECT--
small slice label inside it: yes
INSIDE moves with exploded slice: yes
OUTSIDE moves with exploded slice: yes
RIGHT moves with exploded slice: yes
