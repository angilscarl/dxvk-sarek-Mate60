if dxvk_is_msvc
  d3d10_core_res_args = ['/fo', '@OUTPUT@', '@INPUT@']
else
  d3d10_core_res_args = ['-i', '@INPUT@', '-o', '@OUTPUT@']
endif

d3d10_core_res = custom_target('d3d10_core_resource',
  input: 'version10_core.rc',
  output: 'version10_core' + res_ext,
  command: [wrc] + d3d10_core_res_args,
  depend_files: files('../../version.h.in'),
)

d3d10_core_src = [
  'd3d10_core.cpp',
]

d3d10_core_dll = shared_library('d3d10core'+dll_ext, d3d10_core_src, d3d10_core_res,
  name_prefix         : '',
  dependencies        : [ d3d11_dep ],
  include_directories : dxvk_include_path,
  install             : true,
  vs_module_defs      : 'd3d10core'+def_spec_ext,
)

d3d10_core_dep = declare_dependency(
  link_with           : [ d3d10_core_dll ],
)
