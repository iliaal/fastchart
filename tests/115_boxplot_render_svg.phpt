--TEST--
BoxPlot::renderSvg(): structural validation of vector output
--EXTENSIONS--
fastchart
gd
simplexml
--INI--
asan.detect_leaks=0
--FILE--
<?php
$c = new FastChart\BoxPlot(480, 320);
$c->setBoxes([
    [10, 25, 35, 45, 60],
    ['min' => 5,  'q1' => 20, 'median' => 30,
     'q3' => 40, 'max' => 55, 'outliers' => [2, 70], 'label' => 'B'],
    [15, 28, 38, 48, 65],
])
  ->setCategoryLabels(['A', 'B', 'C'])
  ->setTitle("BoxPlot SVG");

$c->setSvgTextMode(FastChart\Chart::SVG_TEXT_NATIVE);
$svg = $c->renderSvg();

var_dump(is_string($svg));
var_dump(strlen($svg) > 400);
var_dump(str_starts_with($svg, "<?xml "));
var_dump(strpos($svg, "<svg ") !== false);
var_dump(str_ends_with(trim($svg), "</svg>"));

libxml_use_internal_errors(true);
$xml = simplexml_load_string($svg);
var_dump($xml instanceof SimpleXMLElement);

// 3 boxes: each has filled rect + outlined rect = at least 6 rects.
$rect_n = substr_count($svg, "<rect");
echo "rect>=6: ", ($rect_n >= 6 ? "yes" : "no ($rect_n)"), "\n";

// 4 whisker lines + median per box = many lines.
$line_n = substr_count($svg, "<line");
echo "line>=12: ", ($line_n >= 12 ? "yes" : "no ($line_n)"), "\n";

// 2 outliers as circles.
$circ_n = substr_count($svg, "<circle");
echo "circle>=2: ", ($circ_n >= 2 ? "yes" : "no ($circ_n)"), "\n";

var_dump(strpos($svg, "BoxPlot SVG") !== false);
var_dump(strpos($svg, 'viewBox="0 0 480 320"') !== false);

// A dense plot in an SVG dashboard panel has little room at each edge.
$dense = (new FastChart\BoxPlot(120, 120))
    ->setPlotRect(32, 20, 38, 95)
    ->setBoxes(array_fill(0, 6, [10, 25, 35, 45, 60]))
    ->setEdgeColor(0x123456)
    ->setAxisColor(0x234567)
    ->setXAxisVisible(false)
    ->setYAxisVisible(false)
    ->setBorderSides(FastChart\Chart::BORDER_NONE);
$denseXml = simplexml_load_string($dense->renderSvg());
$fillRanges = $bodyRanges = $medianRanges = $capRanges = [];
foreach ($denseXml->g->children() as $shape) {
    if ($shape->getName() === 'rect') {
        $span = (int)$shape['x'] . '-' . ((int)$shape['x'] + (int)$shape['width'] - 1);
        if ((string)$shape['stroke'] === '#123456') {
            // Include the centered half-pixel strokes in the SVG bounds.
            $left = (float)$shape['x'] - 0.5;
            $right = (float)$shape['x'] + (float)$shape['width'] + 0.5;
            $bodyRanges[] = "$left-$right";
        } elseif (str_starts_with((string)$shape['fill'], 'rgba(')) {
            $fillRanges[] = $span;
        }
    }
    if ($shape->getName() !== 'line' || (int)$shape['y1'] !== (int)$shape['y2']) {
        continue;
    }
    $span = (int)$shape['x1'] . '-' . (int)$shape['x2'];
    if ((string)$shape['stroke'] === '#123456') {
        $medianRanges[] = $span;
    } elseif ((string)$shape['stroke'] === '#234567') {
        $capRanges[] = $span;
    }
}
echo 'fills: ', implode(' ', $fillRanges), "\n";
echo 'bodies: ', implode(' ', $bodyRanges), "\n";
echo 'medians: ', implode(' ', $medianRanges), "\n";
echo 'caps: ', implode(' ', $capRanges), "\n";

echo "OK\n";
--EXPECT--
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
rect>=6: yes
line>=12: yes
circle>=2: yes
bool(true)
bool(true)
fills: 32-34 32-35 32-36 33-37 34-38 35-38
bodies: 32-35.5 32-36.5 32-37.5 32.5-38.5 33.5-39 34.5-39
medians: 32-34 32-35 32-36 33-37 34-38 35-38
caps: 32-33 32-33 33-34 33-34 33-35 33-35 34-36 34-36 35-37 35-37 36-37 36-37
OK
