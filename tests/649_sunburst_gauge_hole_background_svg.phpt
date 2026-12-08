--TEST--
SunburstChart and GaugeChart skip the opaque hole fill when the canvas shows through
--EXTENSIONS--
fastchart
--FILE--
<?php
use FastChart\GaugeChart;
use FastChart\SunburstChart;

$path = tempnam(sys_get_temp_dir(), 'fc-holes-');
try {
    // A 4x4 solid pink PNG; embedding does not require an output codec.
    file_put_contents($path, base64_decode(
        'iVBORw0KGgoAAAANSUhEUgAAAAQAAAAECAIAAAAmkwkpAAAAFElEQVR4nGN8KT6ZAQaYGJAAbg4AUBABmyOhjqEAAAAASUVORK5CYII='
    ));
    $charts = [
        'sunburst' => (new SunburstChart(400, 400))->setHierarchy([
            'label' => 'root',
            'children' => [['label' => 'A', 'value' => 1], ['label' => 'B', 'value' => 2]],
        ]),
        'gauge' => (new GaugeChart(400, 300))->setRange(0, 100)->setValue(90),
        'gauge_solid' => (new GaugeChart(400, 300))->setRange(0, 100)->setValue(90)
            ->setStyle(GaugeChart::STYLE_SOLID),
    ];
    foreach ($charts as $name => $chart) {
        $chart->setBackgroundColor(0x123456);
        $plain = $chart->renderSvg();
        $hole = '/<circle [^>]*fill="#123456"\/>/';
        $variants = [
            'transparent' => (clone $chart)->setTransparentBackground(true)->renderSvg(),
            'image' => (clone $chart)->setBackgroundImage($path)->renderSvg(),
            'plot' => (clone $chart)->setPlotRect(20, 20, 380, 280)->renderSvg(),
        ];
        printf("%s plain=%d", $name, preg_match($hole, $plain));
        foreach ($variants as $k => $svg) {
            printf(" %s=%d", $k, preg_match($hole, $svg));
        }
        echo "\n";
        if (!str_contains($variants['image'], '<image ')) {
            echo "$name lost the background image\n";
        }
    }
} finally {
    unlink($path);
}
?>
--EXPECT--
sunburst plain=1 transparent=0 image=0 plot=0
gauge plain=1 transparent=0 image=0 plot=0
gauge_solid plain=1 transparent=0 image=0 plot=0
