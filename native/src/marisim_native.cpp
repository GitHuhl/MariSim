#include "marisim_native.h"

#include <godot_cpp/core/class_db.hpp>

using namespace godot;

void MariSimNative::_bind_methods() {
	ClassDB::bind_static_method("MariSimNative", D_METHOD("get_version"), &MariSimNative::get_version);
}

String MariSimNative::get_version() {
	return "0.1.0";
}
