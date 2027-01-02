cmake_minimum_required(VERSION 3.16)
set(COMPONENTS main)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(phy_link)

# ESP-IDF v5.4.4 adds both spellings to the PHY component.
idf_component_get_property(phy esp_phy COMPONENT_LIB)
get_target_property(libs ${phy} INTERFACE_LINK_LIBRARIES)
list(REMOVE_ITEM libs btbb libbtbb.a phy libphy.a)
set_property(TARGET ${phy} PROPERTY INTERFACE_LINK_LIBRARIES "${libs}")
