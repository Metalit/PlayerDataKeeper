#include "main.hpp"

#include "config.hpp"
#include "hooks.hpp"
#include "beatsaber-hook/utils.hpp"
#include "scotland2/modloader.h"

#include <fcntl.h>

#include "GlobalNamespace/BeatmapCharacteristic.hpp"
#include "GlobalNamespace/BeatmapCharacteristicSO.hpp"
#include "GlobalNamespace/ColorSchemesSettings.hpp"
#include "GlobalNamespace/EnvironmentInfoSO.hpp"
#include "GlobalNamespace/EnvironmentType.hpp"
#include "GlobalNamespace/EnvironmentsListModel.hpp"
#include "GlobalNamespace/GameplayModifiers.hpp"
#include "GlobalNamespace/MultiplayerModeSettings.hpp"
#include "GlobalNamespace/OverrideEnvironmentSettings.hpp"
#include "GlobalNamespace/PlayerAgreements.hpp"
#include "GlobalNamespace/PlayerAllOverallStatsData.hpp"
#include "GlobalNamespace/PlayerData.hpp"
#include "GlobalNamespace/PlayerDataFileModel.hpp"
#include "GlobalNamespace/PlayerLevelStatsData.hpp"
#include "GlobalNamespace/PlayerMissionStatsData.hpp"
#include "GlobalNamespace/PlayerSaveData.hpp"
#include "GlobalNamespace/PlayerSpecificSettings.hpp"
#include "GlobalNamespace/PracticeSettings.hpp"
#include "System/Collections/Generic/List_1.hpp"
#include "System/IO/File.hpp"
#include "System/ValueTuple_2.hpp"

using namespace GlobalNamespace;
using namespace System::IO;
using namespace System::Collections::Generic;

namespace fs = std::filesystem;

static constexpr auto TEMP_SUFFIX = ".pdk";

static std::mutex copyMutex;

static bool lightsSet = false;
static fs::path filesPath;
static fs::path localFilesPath;

static inline fs::path GetBackupPath() {
    return getConfig().backupPath.GetValue();
}

static inline fs::path GetLocalsBackupPath() {
    return GetBackupPath() / localFilesDir;
}

static bool SafeCopy(fs::path const& source, fs::path const& dest) {
    std::lock_guard lock(copyMutex);
    std::error_code ec;

    fs::path temp = dest;
    temp += TEMP_SUFFIX;

    i2c::on_scope_exit cleanup([&temp, &ec]() { fs::remove(temp, ec); });

    fs::copy_file(source, temp, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        logger.error("Could not write temporary file: {}", ec.message());
        return false;
    }

    auto sourceSize = fs::file_size(source, ec);
    auto tempSize = fs::file_size(temp, ec);
    if (ec) {
        logger.error("Could not read file sizes: {}", ec.message());
        return false;
    }
    if (sourceSize != tempSize) {
        logger.error("Temporary file is {} bytes, expected {}", tempSize, sourceSize);
        return false;
    }

    int fd = open(temp.c_str(), O_RDONLY | O_CLOEXEC);
    int sync = fd < 0 || fsync(fd) ? errno : 0;
    close(fd);
    if (sync && sync != EINVAL && sync != EOPNOTSUPP) {
        logger.error("Could not flush temporary file: {}", ec.message());
        return false;
    }

    fs::rename(temp, dest, ec);
    if (ec) {
        logger.error("Could not move temporary file into place: {}", ec.message());
        return false;
    }
    return true;
}

static void BackupIfInFolder(fs::path const& file, fs::path const& folder, fs::path const& backupFolder) {
    if (folder.empty() || file.parent_path() != folder || std::regex_search(file.filename().string(), blacklist))
        return;

    std::error_code ec;
    if (!fs::is_regular_file(file, ec))
        return;

    fs::create_directories(backupFolder, ec);
    if (ec) {
        logger.error("Failed to create backup folder {}: {}", backupFolder.string(), ec.message());
        return;
    }

    auto dest = backupFolder / file.filename();
    logger.info("Copying for backup: {} -> {}", file.string(), dest.string());
    SafeCopy(file, dest);
}

static void HandleSave(StringW path) {
    if (!path)
        return;
    try {
        std::string filePath = path;
        std::error_code ec;
        auto fullPath = fs::canonical(filePath, ec);
        if (ec) {
            logger.error("Failed to resolve saved file {}: {}", filePath, ec.message());
            return;
        }
        logger.info("File saved, path: {} ({})", fullPath.string(), filePath);

        BackupIfInFolder(fullPath, filesPath, GetBackupPath());
        BackupIfInFolder(fullPath, localFilesPath, GetLocalsBackupPath());
    } catch (std::exception const& e) {
        logger.error("Unexpected error backing up {}: {}", path, e.what());
    }
}

MAKE_AUTO_HOOK_MATCH(File_WriteAllText, &File::WriteAllText, void, StringW path, StringW contents) {
    File_WriteAllText(path, contents);
    HandleSave(path);
}

MAKE_AUTO_HOOK_MATCH(
    File_Replace,
    &File::Replace,
    void,
    StringW sourceFileName,
    StringW destinationFileName,
    StringW destinationBackupFileName,
    bool ignoreMetadataErrors
) {
    File_Replace(sourceFileName, destinationFileName, destinationBackupFileName, ignoreMetadataErrors);
    HandleSave(destinationFileName);
}

MAKE_AUTO_HOOK_MATCH(
    PlayerData_ctor,
    &PlayerData::_ctor,
    void,
    PlayerData* self,
    StringW playerId,
    StringW playerName,
    bool shouldShowTutorialPrompt,
    bool shouldShow360Warning,
    bool agreedToEula,
    bool didSelectLanguage,
    bool agreedToMultiplayerDisclaimer,
    int didSelectRegionVersion,
    StringW selectedAvatarSystemTypeId,
    PlayerAgreements* playerAgreements,
    BeatmapDifficulty lastSelectedBeatmapDifficulty,
    BeatmapCharacteristic lastSelectedBeatmapCharacteristic,
    GameplayModifiers* gameplayModifiers,
    PlayerSpecificSettings* playerSpecificSettings,
    PracticeSettings* practiceSettings,
    PlayerAllOverallStatsData* playerAllOverallStatsData,
    List_1<PlayerLevelStatsData*>* levelsStatsData,
    List_1<PlayerMissionStatsData*>* missionsStatsData,
    List_1<StringW>* showedMissionHelpIds,
    List_1<StringW>* guestPlayerNames,
    ColorSchemesSettings* colorSchemesSettings,
    OverrideEnvironmentSettings* overrideEnvironmentSettings,
    List_1<StringW>* favoritesLevelIds,
    MultiplayerModeSettings* multiplayerModeSettings,
    int currentDlcPromoDisplayCount,
    StringW currentDlcPromoId,
    OculusStudios::Platform::Core::UserAgeCategory userAgeCategory,
    PlayerSensitivityFlag desiredSensitivityFlag,
    List_1<System::ValueTuple_2<StringW, int>>* promoCounters
) {
    if (!lightsSet) {
        playerSpecificSettings->_environmentEffectsFilterDefaultPreset = EnvironmentEffectsFilterPreset::AllEffects;
        playerSpecificSettings->_environmentEffectsFilterExpertPlusPreset = EnvironmentEffectsFilterPreset::AllEffects;
        lightsSet = true;
    }

    PlayerData_ctor(
        self,
        playerId,
        playerName,
        shouldShowTutorialPrompt,
        shouldShow360Warning,
        agreedToEula,
        didSelectLanguage,
        agreedToMultiplayerDisclaimer,
        didSelectRegionVersion,
        selectedAvatarSystemTypeId,
        playerAgreements,
        lastSelectedBeatmapDifficulty,
        lastSelectedBeatmapCharacteristic,
        gameplayModifiers,
        playerSpecificSettings,
        practiceSettings,
        playerAllOverallStatsData,
        levelsStatsData,
        missionsStatsData,
        showedMissionHelpIds,
        guestPlayerNames,
        colorSchemesSettings,
        overrideEnvironmentSettings,
        favoritesLevelIds,
        multiplayerModeSettings,
        currentDlcPromoDisplayCount,
        currentDlcPromoId,
        userAgeCategory,
        desiredSensitivityFlag,
        promoCounters
    );
}

MAKE_AUTO_HOOK_MATCH(
    PlayerDataFileModel_LoadFromCurrentVersion,
    &PlayerDataFileModel::LoadFromCurrentVersion,
    PlayerData*,
    PlayerDataFileModel* self,
    PlayerSaveData* playerSaveData
) {
    auto loadedData = PlayerDataFileModel_LoadFromCurrentVersion(self, playerSaveData);
    if (!loadedData)
        return loadedData;

    auto player = playerSaveData->localPlayers->get_Item(0);

    // fix override environment settings
    bool override = player->overrideEnvironmentSettings->overrideEnvironments;
    auto override360Env = self->GetEnvironmentInfoBySerializedName(player->overrideEnvironmentSettings->override360EnvironmentName);
    auto overrideNormalEnv = self->GetEnvironmentInfoBySerializedName(player->overrideEnvironmentSettings->overrideNormalEnvironmentName);

    if (!override360Env || override360Env->_environmentType != EnvironmentType::Circle)
        override360Env = self->_environmentsListModel->GetFirstEnvironmentInfoWithType(EnvironmentType::Circle);
    if (!overrideNormalEnv || overrideNormalEnv->_environmentType != EnvironmentType::Normal)
        overrideNormalEnv = self->_environmentsListModel->GetFirstEnvironmentInfoWithType(EnvironmentType::Normal);

    loadedData->overrideEnvironmentSettings->overrideEnvironments = override;
    loadedData->overrideEnvironmentSettings->SetEnvironmentInfoForType(EnvironmentType::Circle, override360Env);
    loadedData->overrideEnvironmentSettings->SetEnvironmentInfoForType(EnvironmentType::Normal, overrideNormalEnv);

    return loadedData;
}

static void RestoreFolder(fs::path const& backupFolder, fs::path& destFolder) {
    try {
        if (!fs::exists(backupFolder)) {
            logger.warn("Missing backup folder {}", backupFolder);
            return;
        }
        if (!fs::is_directory(destFolder) && !fs::create_directories(destFolder)) {
            logger.error("Failed to create folder {}", destFolder);
            return;
        }
        for (auto const& file : std::filesystem::directory_iterator(backupFolder)) {
            if (!file.is_regular_file() || std::regex_search(file.path().filename().string(), blacklist))
                continue;
            logger.info("Loading backup: {}", file.path());
            SafeCopy(file, destFolder / file.path().filename());
        }
    } catch (std::exception const& e) {
        logger.error("Unexpected error restoring {}, will disable backups: {}", backupFolder, e.what());
        destFolder.clear();
    }
}

extern "C" __attribute__((visibility("default"))) void setup(CModInfo* info) {
    *info = modInfo.to_c();
    getConfig().Init(modInfo);

    std::error_code ec;
    fs::path externalDir = modloader::get_external_dir();
    fs::create_directories(externalDir, ec);
    auto canonical = fs::canonical(externalDir, ec);
    if (ec)
        logger.error("Failed to resolve game files folder {}, backups disabled: {}", externalDir.string(), ec.message());
    else {
        filesPath = canonical;
        localFilesPath = filesPath.parent_path() / localFilesDir;

        RestoreFolder(GetBackupPath(), filesPath);
        RestoreFolder(GetLocalsBackupPath(), localFilesPath);
    }

    lightsSet = getConfig().lightsSet.GetValue();
    if (!lightsSet)
        getConfig().lightsSet.SetValue(true);

    logger.info("Completed setup!");
}

extern "C" __attribute__((visibility("default"))) void late_load() {
    Hooks::Install();
}
