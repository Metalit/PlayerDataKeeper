#pragma once

#include "paper2_scotland2/logger.hpp"
#include "scotland2/loader.hpp"

#include <regex>

static std::regex const blacklist("tombstone_..|.*\\.tmp|.*\\.pdk");
constexpr auto localFilesDir = "no_backup";

constexpr auto logger = Paper::ConstLoggerContext(MOD_ID);

static inline modloader::ModInfo modInfo = {MOD_ID, VERSION, 0};
