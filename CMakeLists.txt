cmake_minimum_required(VERSION 3.22)
project(NUKE VERSION 1.0.0 LANGUAGES C CXX)
set(JUCE_DIR "" CACHE PATH "Path to a JUCE 8 checkout")
if(JUCE_DIR)
    add_subdirectory("${JUCE_DIR}" juce)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.12 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(NUKE COMPANY_NAME "polS Software" BUNDLE_ID software.pols.nuke
    PLUGIN_MANUFACTURER_CODE PolS PLUGIN_CODE NukE PRODUCT_NAME NUKE
    FORMATS VST3 VST3_CATEGORIES Fx Distortion)
target_sources(NUKE PRIVATE Plugin.cpp)
target_compile_features(NUKE PRIVATE cxx_std_17)
target_compile_definitions(NUKE PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(NUKE PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
