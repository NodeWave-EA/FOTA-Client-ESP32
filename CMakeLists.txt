cmake_minimum_required(VERSION 3.16)
project(fota_core LANGUAGES C)
# This target is the portable core only; it is not an ESP-IDF component.
add_library(fota_core STATIC src/core/FotaVersion.c)
target_include_directories(fota_core PUBLIC src/core)
set_target_properties(fota_core PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES)
