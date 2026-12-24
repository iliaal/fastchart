--TEST--
Label formats: the ' flag is rejected instead of being printed as text
--EXTENSIONS--
fastchart
--FILE--
<?php

/* The validator accepted the POSIX thousands flag, but PHP's own snprintf
 * does not know it: every tick label then read "%'.0f". */

$chart = (new FastChart\LineChart(400, 300))->setSeries([1000, 2000]);
foreach (["%'.0f", "%'08.2f", '%+08.2f'] as $format) {
    try {
        $chart->setYAxisLabelFormat($format);
        echo "$format accepted\n";
    } catch (ValueError $e) {
        echo $e->getMessage(), "\n";
    }
}

?>
--EXPECT--
FastChart\Chart::setYAxisLabelFormat() format must use one numeric conversion (f/F/e/E/g/G), got '%''
FastChart\Chart::setYAxisLabelFormat() format must use one numeric conversion (f/F/e/E/g/G), got '%''
%+08.2f accepted
