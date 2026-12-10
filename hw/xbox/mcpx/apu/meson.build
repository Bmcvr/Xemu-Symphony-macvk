apucap_bridge_lib = static_library(
	'mcpx_apucap_bridge',
	files('apucap_c.cpp'),
	override_options: ['cpp_std=c++20'],
)
apucap_bridge_dep = declare_dependency(link_with: apucap_bridge_lib)

mcpx_ss.add(sdl, apucap_bridge_dep, files(
	'apu.c',
	'debug.c',
	'monitor.c',
	))

subdir('vp')
subdir('dsp')
