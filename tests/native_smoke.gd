extends SceneTree
# Run: godot4 --headless --path . -s res://tests/native_smoke.gd
# Exits non-zero if the MariSim GDExtension did not load.

func _initialize() -> void:
	if not ClassDB.class_exists("MariSimNative"):
		push_error("MariSimNative not registered: GDExtension failed to load (did you run scons in native/?)")
		quit(1)
		return
	print("MariSimNative loaded, version ", ClassDB.class_call_static("MariSimNative", "get_version"))
	quit(0)
