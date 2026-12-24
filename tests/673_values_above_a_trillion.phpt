--TEST--
Treemap, Funnel, Waterfall and graph charts keep values above 1e12
--EXTENSIONS--
fastchart
--FILE--
<?php

/* These setters dropped every value above 1e12 without an error, so the
 * largest companies vanished from a market-cap treemap, and a waterfall
 * continued from the wrong running total. */

function texts(FastChart\Chart $chart): string
{
    $svg = $chart->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE)->renderSvg();
    preg_match_all('/>([a-z]+)<\/text>/', $svg, $m);
    return implode(' ', $m[1]);
}

$entries = [
    ['label' => 'apple', 'value' => 3.5e12],
    ['label' => 'meta', 'value' => 1.4e12],
    ['label' => 'shell', 'value' => 9e11],
];
echo 'treemap: ', texts((new FastChart\Treemap(600, 400))->setItems($entries)), "\n";
echo 'funnel: ', texts((new FastChart\Funnel(600, 400))
    ->setStages($entries)->setShowValues(false)), "\n";
echo 'waterfall: ', texts((new FastChart\Waterfall(600, 400))->setBars($entries)), "\n";
echo 'arc: ', texts((new FastChart\ArcDiagram(600, 400))
    ->setNodes([['label' => 'a'], ['label' => 'b']])
    ->setLinks([['from' => 0, 'to' => 1, 'value' => 2e12]])), "\n";

?>
--EXPECT--
treemap: apple meta shell
funnel: apple meta shell
waterfall: apple meta shell
arc: a b
