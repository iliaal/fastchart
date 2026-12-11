--TEST--
SankeyChart fits minimum-height bars and their ribbons inside the plot
--EXTENSIONS--
fastchart
--FILE--
<?php

foreach ([false, true] as $reverse) {
    $links = [];
    for ($i = 0; $i < 3; $i++) {
        $links[] = ['from' => $reverse ? 4 : $i, 'to' => $reverse ? $i : 4,
                    'value' => $i === 0 ? 10000 : 1];
    }

    // Node 3 is isolated. The dominant link and two tiny ones leave
    // less than two pixels per small bar at the unadjusted flow scale.
    $svg = (new FastChart\SankeyChart(600, 140))
        ->setPlotRect(140, 20, 460, 80)
        ->setNodes(array_fill(0, 5, ['color' => 0x123456]))
        ->setLinks($links)->renderSvg();
    preg_match_all('/<rect x="(\d+)" y="(\d+)" width="14" height="(\d+)" fill="#123456"\/>/',
        $svg, $bars, PREG_SET_ORDER);
    if (count($bars) !== 5) {
        throw new RuntimeException('missing bars');
    }
    foreach ($bars as [, , $y, $height]) {
        if ((int)$y < 20 || (int)$height < 2 || (int)$y + (int)$height > 80) {
            throw new RuntimeException('bar escapes the plot or loses its minimum height');
        }
    }

    preg_match_all('/<polygon points="([^"]+)"/', $svg, $ribbons);
    if (count($ribbons[1]) !== 3) {
        throw new RuntimeException('missing ribbons');
    }
    $points = explode(' ', $ribbons[1][0]);
    if (count($points) !== 50) {
        throw new RuntimeException('unexpected ribbon points');
    }
    foreach ([[$reverse ? 4 : 0, 0, 49], [$reverse ? 0 : 4, 24, 25]] as [$bar, $top, $bottom]) {
        $topY = (int)explode(',', $points[$top])[1];
        $bottomY = (int)explode(',', $points[$bottom])[1];
        $barTop = (int)$bars[$bar][2];
        $barBottom = $barTop + (int)$bars[$bar][3];
        // Polygon coordinates round, while the bar's height truncates.
        if ($topY !== $barTop || $bottomY < $topY + 20 || $bottomY > $barBottom + 1) {
            throw new RuntimeException('dominant ribbon no longer fits its bars');
        }
    }
    echo $reverse ? "fan-out fits\n" : "fan-in fits\n";
}
?>
--EXPECT--
fan-in fits
fan-out fits
