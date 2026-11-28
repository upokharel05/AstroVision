# pybind11 is provided by the Python build environment (see engine/pyproject.toml).
set(PYBIND11_FINDPYTHON ON)
find_package(Python 3.12 REQUIRED COMPONENTS Interpreter Development.Module)
find_package(pybind11 CONFIG REQUIRED)

pybind11_add_module(_core MODULE module.cpp)
target_link_libraries(_core PRIVATE astrovision::core)
astrovision_set_warnings(_core)

install(TARGETS _core LIBRARY DESTINATION astrovision_engine)
