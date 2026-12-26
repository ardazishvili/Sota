@tool
extends RefCounted

# Distances along the displaced shoreline are in tile diameters.
const EPSILON := 0.000001

var runs: Array[Dictionary] = []
var fallback := false
var phase := 0.0
var _total: float
var _closed: bool
var _transition: float


func generate(length: float, closed: bool, seed_value: int, playa: Vector2, cliff: Vector2,
		width: Vector2, height: Vector2, transition: float, exposure: Callable) -> void:
	assert(length > 0.0 and playa.x > 0.0 and cliff.x > 0.0)
	runs.clear()
	_total = length
	_closed = closed
	_transition = transition
	phase = 0.0
	var rng := RandomNumberGenerator.new()
	rng.seed = seed_value
	# Each feasible arrangement is described by its counts and first profile.
	# Even counts close a loop without joining two runs of the same kind.
	var choices: Array[Vector3i] = []
	# Keep sums in scalar precision. Decimal Inspector values originate in
	# float32 vectors, so accept tiny errors at the exact limits.
	var minimum := playa.x + cliff.x
	var maximum := playa.y + cliff.y
	for pairs in range(floori((length + EPSILON) / minimum) + 1):
		var low := minimum * pairs - EPSILON
		var high := maximum * pairs + EPSILON
		if pairs > 0 and length >= low and length <= high:
			choices.append(Vector3i(pairs, pairs, 0))
			choices.append(Vector3i(pairs, pairs, 1))
		if closed and pairs > 0:
			continue
		if length >= low + playa.x and length <= high + playa.y:
			choices.append(Vector3i(pairs + 1, pairs, 0))
		if length >= low + cliff.x and length <= high + cliff.y:
			choices.append(Vector3i(pairs, pairs + 1, 1))

	fallback = choices.is_empty()
	if fallback:
		var rock: bool = exposure.call(length * 0.5) > 0.0
		choices.append(Vector3i(0, 1, 1) if rock else Vector3i(1, 0, 0))

	# Score seeded candidates at identical locations so a longer run gets
	# proportional weight regardless of the number of segments.
	var scores := PackedFloat32Array()
	var samples := maxi(1, ceili(length * 6.0))
	for i in samples:
		scores.append(exposure.call((i + 0.5) * length / samples))
	var best := -INF
	for attempt in 32:
		var pick := attempt % choices.size()
		if choices.size() > 32:
			pick = rng.randi_range(0, choices.size() - 1)
		var candidate := _partition(choices[pick], playa, cliff, rng)
		var rotation := rng.randf() * length if closed else 0.0
		var score := 0.0
		var index := 0
		for i in samples:
			var offset := (i + 0.5) * length / samples
			while index + 1 < candidate.size() and offset >= candidate[index + 1].start:
				index += 1
			var location := posmod(i + roundi(rotation * samples / length), samples)
			score += scores[location] if candidate[index].rock else -scores[location]
		if score > best:
			best = score
			runs = candidate
			phase = rotation
	for run in runs:
		run.width = rng.randf_range(width.x, width.y)
		run.height = rng.randf_range(height.x, height.y)


func _partition(choice: Vector3i, playa: Vector2, cliff: Vector2,
		rng: RandomNumberGenerator) -> Array[Dictionary]:
	var result: Array[Dictionary] = []
	var remaining_min := playa.x * choice.x + cliff.x * choice.y
	var remaining_max := playa.y * choice.x + cliff.y * choice.y
	var start := 0.0
	for i in choice.x + choice.y:
		var rock := (i + choice.z) % 2 == 1
		var bounds := cliff if rock else playa
		remaining_min -= bounds.x
		remaining_max -= bounds.y
		# Reserve enough length for every subsequent minimum and maximum.
		var low := maxf(bounds.x, _total - start - remaining_max)
		var high := minf(bounds.y, _total - start - remaining_min)
		var span := _total - start if i + 1 == choice.x + choice.y else rng.randf_range(low, high)
		result.append({"start": start, "length": span, "rock": rock})
		start += span
	return result


# Return playa width, rock fraction and cliff height. Center each transition
# on its nominal boundary and keep neighboring transitions from overlapping.
func sample(offset: float) -> Vector3:
	var t := fposmod(offset - phase, _total) if _closed else clampf(offset, 0.0, _total)
	var index := 0
	while index + 1 < runs.size() and t >= runs[index + 1].start:
		index += 1
	var run := runs[index]
	var value := _profile(run)
	if _transition > 0.0 and runs.size() > 1:
		for direction in [-1, 1]:
			var neighbor: int = index + direction
			if not _closed and (neighbor < 0 or neighbor >= runs.size()):
				continue
			var other := runs[posmod(neighbor, runs.size())]
			var half := minf(_transition, minf(run.length, other.length)) * 0.5
			var distance: float = t - run.start if direction < 0 else run.start + run.length - t
			if distance < half:
				return value.lerp(_profile(other), smoothstep(-half, half, -distance))
	return value


static func _profile(run: Dictionary) -> Vector3:
	return Vector3(run.width, 1.0 if run.rock else 0.0, run.height)
