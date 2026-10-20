#include "register_types.h"

#include <gdextension_interface.h>

#include <godot_cpp/core/defs.hpp>
#include <godot_cpp/godot.hpp>

#include "marisim_native.h"
#include "ocean_sampler.h"
#include "prague_sky.h"
#include "sim_world.h"
#include "wake_obstacles.h"
#include "wake_wave_sim.h"

using namespace godot;

void initialize_marisim_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
	GDREGISTER_CLASS(MariSimNative);
	GDREGISTER_CLASS(OceanSampler);
	GDREGISTER_CLASS(SimWorld);
	GDREGISTER_CLASS(WakeWaveSim);
	GDREGISTER_CLASS(WakeObstacles);
	GDREGISTER_CLASS(PragueSky);
}

void uninitialize_marisim_module(ModuleInitializationLevel p_level) {
	if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
		return;
	}
}

extern "C" {
GDExtensionBool GDE_EXPORT marisim_library_init(GDExtensionInterfaceGetProcAddress p_get_proc_address, GDExtensionClassLibraryPtr p_library, GDExtensionInitialization *r_initialization) {
	GDExtensionBinding::InitObject init_obj(p_get_proc_address, p_library, r_initialization);

	init_obj.register_initializer(initialize_marisim_module);
	init_obj.register_terminator(uninitialize_marisim_module);
	init_obj.set_minimum_library_initialization_level(MODULE_INITIALIZATION_LEVEL_SCENE);

	return init_obj.init();
}
}
