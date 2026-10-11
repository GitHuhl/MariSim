#pragma once

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/string.hpp>

// Placeholder entry point for the C++ side (physics, CPU wave sampler).
// Exists so the GDExtension build and load path is exercised from day one.
class MariSimNative : public godot::RefCounted {
	GDCLASS(MariSimNative, godot::RefCounted)

protected:
	static void _bind_methods();

public:
	static godot::String get_version();
};
