--TEST--
A leading null does not change how pie slices and series lists are read
--EXTENSIONS--
fastchart
--FILE--
<?php

$pie = fn(array $data) => (new FastChart\PieChart(400, 300))->setSlices($data)->renderSvg();
$ring = fn(array $data) => (new FastChart\PieChart(400, 300))->setRings([$data])->renderSvg();

$slices = ['B' => 30, 'C' => 70];
foreach (['setSlices' => $pie, 'setRings' => $ring] as $name => $draw) {
	try {
		$ok = $draw(['A' => null] + $slices) === $draw($slices + ['A' => null])
			? "yes" : "NO";
	} catch (Throwable $e) {
		$ok = $e->getMessage();
	}
	echo "$name: $ok\n";
}

$dicts = [['label' => 'B', 'value' => 30], ['label' => 'C', 'value' => 70]];
echo "slice dicts: ",
	$pie([null, ...$dicts]) === $pie($dicts) ? "yes" : "NO", "\n";

$series = [
	'LineChart' => ['setSeries', ['data' => [1, 2, 3]]],
	'ScatterChart' => ['setPoints', ['data' => [[1, 2], [3, 4]]]],
	'RadarChart' => ['setSeries', ['data' => [1, 2, 3]]],
	'PolarChart' => ['setSeries', ['data' => [[0, 1], [90, 2], [180, 3]]]],
];
foreach ($series as $name => [$method, $one]) {
	$draw = fn(array $data) => (new ("FastChart\\$name")(400, 300))->$method($data)->renderSvg();
	try {
		$ok = $draw([null, $one]) === $draw([$one]) ? "yes" : "NO";
	} catch (Throwable $e) {
		$ok = $e->getMessage();
	}
	echo "$name: $ok\n";
}
?>
--EXPECT--
setSlices: yes
setRings: yes
slice dicts: yes
LineChart: yes
ScatterChart: yes
RadarChart: yes
PolarChart: yes
