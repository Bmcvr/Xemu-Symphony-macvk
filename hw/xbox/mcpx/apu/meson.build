apucap_bridge_deps = []
if host_machine.system() == 'windows'
	cxx = meson.get_compiler('cpp')
	apucap_bridge_deps += cxx.find_library('ole32')
endif

apucap_bridge_lib = static_library(
	'mcpx_apucap_bridge',
	files('apucap_c.cpp', 'spatial_win.cpp'),
	override_options: ['cpp_std=c++20'],
)
apucap_bridge_dep = declare_dependency(
	link_with: apucap_bridge_lib,
	dependencies: apucap_bridge_deps,
)

mcpx_ss.add(sdl, apucap_bridge_dep, files(
	'apu.c',
	'debug.c',
	'monitor.c',
	))

subdir('vp')
subdir('dsp')
