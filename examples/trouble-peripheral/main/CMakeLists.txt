# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
idf_component_register(SRCS "main.c" INCLUDE_DIRS "." REQUIRES blecore_bthci esp_hw_support esp_timer)
# The TrouBLE app (../src/lib.rs) is a Rust staticlib built by cargo (stable, riscv32imc-unknown-none-elf).
set(cargo_dir "${CMAKE_BINARY_DIR}/cargo")
set(rust_lib "${cargo_dir}/riscv32imc-unknown-none-elf/release/libtrouble_peripheral.a")
add_custom_target(trouble_rust
    COMMAND cargo build --release -j 4 --target riscv32imc-unknown-none-elf --target-dir "${cargo_dir}"
    WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/.."
    BYPRODUCTS "${rust_lib}" USES_TERMINAL)
add_prebuilt_library(trouble_rs "${rust_lib}" PRIV_REQUIRES blecore_bthci esp_timer)
add_dependencies(${COMPONENT_LIB} trouble_rust)
target_link_libraries(${COMPONENT_LIB} PRIVATE trouble_rs)
