@tool
extends HFlowContainer

const TEMPERATURE_BIAS := &"north_south_temperature_bias"
const MOISTURE_IRREGULARITY := &"moisture_gradient_irregularity"

var _undo_redo: EditorUndoRedoManager
var _terrain: Node3D
var _settings: Resource
var _numbers: Dictionary[StringName, SpinBox] = {}
var _cutoffs: Dictionary[StringName, Array] = {}

var _temperature_bias: SpinBox
var _temperature_bias_row: HBoxContainer
var _moisture_irregularity: SpinBox
var _moisture_irregularity_row: HBoxContainer


func _init(undo_redo: EditorUndoRedoManager) -> void:
	_undo_redo = undo_redo
	add_theme_constant_override("h_separation", 14)
	_add_number("Seed", &"seed", -2147483648, 2147483647, 1)
	var shuffle := Button.new()
	shuffle.text = "Randomize Seed"
	shuffle.pressed.connect(_randomize_seed)
	add_child(shuffle)
	_add_number("Moisture frequency", &"moisture_frequency", 0.0001, 10.0, 0.0001, true)
	_add_cutoffs("Moisture cutoffs", &"moisture_cutoffs", "Dry → moderate", "Moderate → wet")
	_moisture_irregularity = _number(0.0, 1.0, 0.01)
	_moisture_irregularity.tooltip_text = "Bend the moisture boundaries and vary band width while keeping the dry-to-wet order."
	_moisture_irregularity.value_changed.connect(_change_moisture_irregularity)
	_moisture_irregularity_row = _row("Moisture irregularity")
	_moisture_irregularity_row.add_child(_moisture_irregularity)
	_add_number("Shore moisture boost", &"shore_moisture_boost", 0.0, 1.0, 0.01)
	_add_number("Temperature frequency", &"temperature_frequency", 0.0001, 10.0, 0.0001, true)
	_add_cutoffs("Temperature cutoffs", &"temperature_cutoffs", "Cold → temperate", "Temperate → hot")
	_temperature_bias = _number(0.0, 1.0, 0.01)
	_temperature_bias.tooltip_text = "Blend temperature noise with a cooler north and warmer south."
	_temperature_bias.value_changed.connect(_change_temperature_bias)
	_temperature_bias_row = _row("North–south temperature bias")
	_temperature_bias_row.add_child(_temperature_bias)


func is_initialized() -> bool:
	return is_instance_valid(_temperature_bias) and is_instance_valid(_moisture_irregularity) and _numbers.has(&"shore_moisture_boost")


func sync(terrain: Node3D) -> void:
	_terrain = terrain
	_settings = terrain.call("get_climate_settings") if is_instance_valid(terrain) else null
	visible = _settings != null
	if _settings == null:
		return
	for property in _numbers:
		var input := _numbers[property]
		var value: Variant = _settings.get(property)
		input.get_parent().visible = value != null and (property != &"shore_moisture_boost"
				or _terrain.has_method("get_latitude_moisture"))
		if value != null:
			input.set_value_no_signal(value)
	for property in _cutoffs:
		var pair: Vector2 = _settings.get(property)
		var inputs: Array = _cutoffs[property]
		inputs[0].set_value_no_signal(pair.x)
		inputs[1].set_value_no_signal(pair.y)
	_temperature_bias_row.visible = _terrain.has_method("get_" + TEMPERATURE_BIAS)
	if _temperature_bias_row.visible:
		_temperature_bias.set_value_no_signal(_terrain.get(TEMPERATURE_BIAS))
	var has_gradient := _terrain.has_method("get_latitude_moisture") and bool(_terrain.get("latitude_moisture"))
	_moisture_irregularity_row.visible = has_gradient and _terrain.has_method("get_" + MOISTURE_IRREGULARITY)
	var irregularity := 0.0
	if _moisture_irregularity_row.visible:
		irregularity = _terrain.get(MOISTURE_IRREGULARITY)
		_moisture_irregularity.set_value_no_signal(irregularity)
	var moisture_is_fixed := has_gradient and is_zero_approx(irregularity)
	_numbers[&"moisture_frequency"].editable = not moisture_is_fixed
	_numbers[&"moisture_frequency"].tooltip_text = "Increase Moisture irregularity to use moisture noise." if moisture_is_fixed else ""


func _add_number(title: String, property: StringName, minimum: float, maximum: float,
		step: float, allow_greater := false) -> void:
	var input := _number(minimum, maximum, step)
	input.allow_greater = allow_greater
	input.value_changed.connect(_change_number.bind(property, title))
	_row(title).add_child(input)
	_numbers[property] = input


func _add_cutoffs(title: String, property: StringName, lower_label: String, upper_label: String) -> void:
	var row := _row(title)
	var inputs: Array[SpinBox] = []
	for label in [lower_label, upper_label]:
		var input := _number(0.0, 1.0, 0.001)
		input.tooltip_text = label
		input.value_changed.connect(_change_cutoff.bind(property, title, inputs.size()))
		row.add_child(input)
		inputs.append(input)
	_cutoffs[property] = inputs


func _row(title: String) -> HBoxContainer:
	var row := HBoxContainer.new()
	var label := Label.new()
	label.text = title
	row.add_child(label)
	add_child(row)
	return row


func _number(minimum: float, maximum: float, step: float) -> SpinBox:
	var input := SpinBox.new()
	input.min_value = minimum
	input.max_value = maximum
	input.step = step
	input.custom_minimum_size.x = 94
	return input


func _randomize_seed() -> void:
	_change_number(randi_range(-2147483648, 2147483647), &"seed", "Seed")


func _change_number(value: float, property: StringName, title: String) -> void:
	if _settings != null:
		_edit(_settings, property, int(value) if property == &"seed" else value, title)


func _change_cutoff(value: float, property: StringName, title: String, index: int) -> void:
	if _settings == null:
		return
	var pair: Vector2 = _settings.get(property)
	# Keep both thresholds ordered, including when a value is typed or pasted.
	pair[index] = minf(value, pair.y - 0.001) if index == 0 else maxf(value, pair.x + 0.001)
	pair[index] = clampf(pair[index], 0.0, 1.0)
	if pair.x < pair.y:
		_edit(_settings, property, pair, title)
	sync(_terrain)


func _change_moisture_irregularity(value: float) -> void:
	if is_instance_valid(_terrain):
		_edit(_terrain, MOISTURE_IRREGULARITY, value, "Moisture irregularity")


func _change_temperature_bias(value: float) -> void:
	if is_instance_valid(_terrain):
		_edit(_terrain, TEMPERATURE_BIAS, value, "North–south temperature bias")


func _edit(target: Object, property: StringName, value: Variant, title: String) -> void:
	if not is_instance_valid(_terrain):
		return
	var previous: Variant = target.get(property)
	if previous == value:
		return
	_undo_redo.create_action("Change " + title, UndoRedo.MERGE_DISABLE, _terrain)
	_undo_redo.add_do_property(target, property, value)
	_undo_redo.add_undo_property(target, property, previous)
	_undo_redo.commit_action()
