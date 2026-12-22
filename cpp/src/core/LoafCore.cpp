#include "LoafCore.hpp"

#include "../desktop/NativeBridge.hpp"
#include "../desktop/DocumentPageProvider.hpp"
#include "../desktop/thumbnail/Provider.hpp"
#include "AppLaunchService.hpp"
#include "AppearanceController.hpp"
#include "ArchiveController.hpp"
#include "CoreHelpers.hpp"
#include "DiskFormatController.hpp"
#include "DiskUsageController.hpp"
#include "DriveController.hpp"
#include "../desktop/DiskImageService.hpp"
#include "../desktop/usbflash/Service.hpp"
#include "FileInspectionController.hpp"
#include "FileOperationsController.hpp"
#include "NetworkController.hpp"
#include "OperationTracker.hpp"
#include "PlacesController.hpp"
#include "SettingsStore.hpp"
#include "ShareController.hpp"
#include "UsbFlashController.hpp"
#include "Util.hpp"

namespace loaf {

    CLoafCore::CLoafCore(QObject* parent) :
        QObject(parent), mOperationTracker(new COperationTracker(this)), mShareController(new CShareController(this)), mDriveController(new CDriveController(this)),
        mAppearance(new CAppearanceController(this)), mAppLaunch(new CAppLaunchService(this)), mNetwork(new CNetworkController(this)),
        mPlaces(new CPlacesController([this]() { return SPlacesContext{mAppearance->pcName(), mAppearance->hostname(), mAppearance->deviceType(), mNetwork->profiles()}; }, this)),
        mFileOps(new CFileOperationsController(mOperationTracker, this)), mFileInspection(new CFileInspectionController(this)),
        mArchive(new CArchiveController(mOperationTracker, this)), mDiskUsage(new CDiskUsageController(this)),
        mUsbFlash(new CUsbFlashController(mOperationTracker, mDriveController, this)), mDiskFormat(new CDiskFormatController(mOperationTracker, mDriveController, this)) {
        connect(mOperationTracker, &COperationTracker::operationsJsonChanged, this, &CLoafCore::operations_jsonChanged);
        connect(mOperationTracker, &COperationTracker::busyChanged, this, &CLoafCore::busyChanged);
        connect(mShareController, &CShareController::cloudflaredReadyChanged, this, &CLoafCore::cloudflared_readyChanged);
        connect(mShareController, &CShareController::shareLinkReady, this, &CLoafCore::share_link_ready);
        connect(mShareController, &CShareController::shareLinkError, this, &CLoafCore::share_link_error);
        connect(mShareController, &CShareController::notify, this, &CLoafCore::notify);
        connect(mDriveController, &CDriveController::drivesJsonChanged, this, &CLoafCore::drives_jsonChanged);
        connect(mDriveController, &CDriveController::mountTableChanged, this, [this]() {
            mNetwork->refreshMountStatus();
            mPlaces->loadPlaces();
        });
        connect(mDriveController, &CDriveController::notify, this, &CLoafCore::notify);
        connect(mDriveController, &CDriveController::operationFinished, this, &CLoafCore::operation_finished);
        connect(mDriveController, &CDriveController::passwordRequired, this, &CLoafCore::password_required);
        connect(mAppearance, &CAppearanceController::isDarkChanged, this, &CLoafCore::is_darkChanged);
        connect(mAppearance, &CAppearanceController::wallpaperColorsJsonChanged, this, &CLoafCore::wallpaper_colors_jsonChanged);
        connect(mAppearance, &CAppearanceController::iconThemeChanged, this, &CLoafCore::icon_themeChanged);
        connect(mAppearance, &CAppearanceController::pcNameChanged, this, [this]() {
            emit pc_nameChanged();
            load_places();
        });
        connect(mAppLaunch, &CAppLaunchService::notify, this, &CLoafCore::notify);
        connect(mAppLaunch, &CAppLaunchService::mtpPreviewReady, this, &CLoafCore::mtp_preview_ready);
        connect(mNetwork, &CNetworkController::networkProfilesJsonChanged, this, &CLoafCore::network_profiles_jsonChanged);
        connect(mNetwork, &CNetworkController::smbProfilesJsonChanged, this, &CLoafCore::smb_profiles_jsonChanged);
        connect(mNetwork, &CNetworkController::smbDiscoveredJsonChanged, this, &CLoafCore::smb_discovered_jsonChanged);
        connect(mNetwork, &CNetworkController::smbDiscoveryScanningChanged, this, &CLoafCore::smb_discovery_scanningChanged);
        connect(mNetwork, &CNetworkController::rcloneRemotesJsonChanged, this, &CLoafCore::rclone_remotes_jsonChanged);
        connect(mNetwork, &CNetworkController::rcloneAvailableChanged, this, &CLoafCore::rclone_availableChanged);
        connect(mNetwork, &CNetworkController::rcloneScanningChanged, this, &CLoafCore::rclone_scanningChanged);
        connect(mNetwork, &CNetworkController::placesRefreshNeeded, this, &CLoafCore::load_places);
        connect(mNetwork, &CNetworkController::notify, this, &CLoafCore::notify);
        connect(mNetwork, &CNetworkController::passwordRequired, this, &CLoafCore::password_required);
        connect(mNetwork, &CNetworkController::hostKeyConfirmRequired, this, &CLoafCore::host_key_confirm_required);
        connect(mNetwork, &CNetworkController::smbMounted, this, &CLoafCore::smb_mounted);
        connect(mPlaces, &CPlacesController::placesJsonChanged, this, &CLoafCore::places_jsonChanged);
        connect(mPlaces, &CPlacesController::frequentDirsJsonChanged, this, &CLoafCore::frequent_dirs_jsonChanged);
        connect(mPlaces, &CPlacesController::notify, this, &CLoafCore::notify);
        connect(mFileOps, &CFileOperationsController::canUndoChanged, this, &CLoafCore::can_undoChanged);
        connect(mFileOps, &CFileOperationsController::canRedoChanged, this, &CLoafCore::can_redoChanged);
        connect(mFileOps, &CFileOperationsController::trashEmptyChanged, this, &CLoafCore::trash_emptyChanged);
        connect(mFileOps, &CFileOperationsController::notify, this, &CLoafCore::notify);
        connect(mFileOps, &CFileOperationsController::operationFinished, this, &CLoafCore::operation_finished);
        connect(mFileOps, &CFileOperationsController::starredChanged, this, &CLoafCore::starred_changed);
        connect(mFileOps, &CFileOperationsController::permissionsChanged, this, &CLoafCore::permissions_changed);
        connect(mFileOps, &CFileOperationsController::templateCreated, this, &CLoafCore::template_created);
        connect(mFileInspection, &CFileInspectionController::dirSizeReady, this, &CLoafCore::dir_size_ready);
        connect(mFileInspection, &CFileInspectionController::itemDetailsReady, this, &CLoafCore::item_details_ready);
        connect(mFileInspection, &CFileInspectionController::quickLookReady, this, &CLoafCore::quick_look_ready);
        connect(mFileInspection, &CFileInspectionController::quickLookLinkResolved, this, &CLoafCore::quick_look_link_resolved);
        connect(mArchive, &CArchiveController::notify, this, &CLoafCore::notify);
        connect(mArchive, &CArchiveController::operationFinished, this, &CLoafCore::operation_finished);
        connect(mArchive, &CArchiveController::passwordRequired, this, &CLoafCore::password_required);
        connect(mDiskUsage, &CDiskUsageController::progress, this, &CLoafCore::disk_usage_progress);
        connect(mDiskUsage, &CDiskUsageController::ready, this, &CLoafCore::disk_usage_ready);
        connect(mUsbFlash, &CUsbFlashController::flashTargetsJsonChanged, this, &CLoafCore::flash_targets_jsonChanged);
        connect(mUsbFlash, &CUsbFlashController::flashImageJsonChanged, this, &CLoafCore::flash_image_jsonChanged);
        connect(mUsbFlash, &CUsbFlashController::flashStateJsonChanged, this, &CLoafCore::flash_state_jsonChanged);
        connect(mUsbFlash, &CUsbFlashController::notify, this, &CLoafCore::notify);
        connect(mDiskFormat, &CDiskFormatController::formatTargetsJsonChanged, this, &CLoafCore::format_targets_jsonChanged);
        connect(mDiskFormat, &CDiskFormatController::formatFilesystemsJsonChanged, this, &CLoafCore::format_filesystems_jsonChanged);
        connect(mDiskFormat, &CDiskFormatController::formatStateJsonChanged, this, &CLoafCore::format_state_jsonChanged);
        connect(mDiskFormat, &CDiskFormatController::notify, this, &CLoafCore::notify);

        load_places();
        refresh_frequent_dirs();
        mFileOps->refreshTrashEmpty();
    }

    CLoafCore::~CLoafCore() {
        mOperationTracker->cancelAll();
    }

    bool CLoafCore::isDark() const {
        return mAppearance->isDark();
    }

    QString CLoafCore::wallpaperColorsJson() const {
        return mAppearance->wallpaperColorsJson();
    }

    QString CLoafCore::hostname() const {
        return mAppearance->hostname();
    }

    QString CLoafCore::deviceType() const {
        return mAppearance->deviceType();
    }

    QString CLoafCore::pcName() const {
        return mAppearance->pcName();
    }

    QString CLoafCore::iconTheme() const {
        return mAppearance->iconTheme();
    }

    bool CLoafCore::lowEndHardware() const {
        return mAppearance->lowEndHardware();
    }

    QString CLoafCore::placesJson() const {
        return mPlaces->placesJson();
    }

    QString CLoafCore::drivesJson() const {
        return mDriveController->drivesJson();
    }

    QString CLoafCore::flashTargetsJson() const {
        return mUsbFlash->flashTargetsJson();
    }

    QString CLoafCore::flashImageJson() const {
        return mUsbFlash->flashImageJson();
    }

    QString CLoafCore::flashStateJson() const {
        return mUsbFlash->flashStateJson();
    }

    QString CLoafCore::formatTargetsJson() const {
        return mDiskFormat->formatTargetsJson();
    }

    QString CLoafCore::formatFilesystemsJson() const {
        return mDiskFormat->formatFilesystemsJson();
    }

    QString CLoafCore::formatStateJson() const {
        return mDiskFormat->formatStateJson();
    }

    QString CLoafCore::operationsJson() const {
        return mOperationTracker->operationsJson();
    }

    QString CLoafCore::frequentDirsJson() const {
        return mPlaces->frequentDirsJson();
    }

    QString CLoafCore::networkProfilesJson() const {
        return mNetwork->networkProfilesJson();
    }

    QString CLoafCore::smbProfilesJson() const {
        return mNetwork->smbProfilesJson();
    }

    QString CLoafCore::smbDiscoveredJson() const {
        return mNetwork->smbDiscoveredJson();
    }

    bool CLoafCore::smbDiscoveryScanning() const {
        return mNetwork->smbDiscoveryScanning();
    }

    QString CLoafCore::rcloneRemotesJson() const {
        return mNetwork->rcloneRemotesJson();
    }

    bool CLoafCore::rcloneAvailable() const {
        return mNetwork->rcloneAvailable();
    }

    bool CLoafCore::rcloneScanning() const {
        return mNetwork->rcloneScanning();
    }

    bool CLoafCore::busy() const {
        return mOperationTracker->busy();
    }

    bool CLoafCore::canUndo() const {
        return mFileOps->canUndo();
    }

    bool CLoafCore::canRedo() const {
        return mFileOps->canRedo();
    }

    bool CLoafCore::trashEmpty() const {
        return mFileOps->trashEmpty();
    }

    bool CLoafCore::cloudflaredReady() const {
        return mShareController->cloudflaredReady();
    }

    QString CLoafCore::version() const {
        return QStringLiteral(LOAF_VERSION);
    }

    QString CLoafCore::channel() const {
        return QStringLiteral(LOAF_CHANNEL);
    }

    QString CLoafCore::buildCommit() const {
        return QStringLiteral(LOAF_BUILD_COMMIT);
    }

    QString CLoafCore::getSetting(const QString& key) const {
        const auto val = CSettingsStore::get(key.toStdString());
        return val.has_value() ? QString::fromStdString(*val) : QString{};
    }

    void CLoafCore::setSetting(const QString& key, const QString& value) {
        CSettingsStore::set(key.toStdString(), value.toStdString());
    }

    void CLoafCore::reloadWallpaperColors() {
        mAppearance->reloadWallpaperColors();
    }

    QString CLoafCore::wallpaperPaletteSourcesJson() const {
        return mAppearance->wallpaperPaletteSourcesJson();
    }

    QString CLoafCore::effective_language() const {
        return mAppearance->effectiveLanguage();
    }

    void CLoafCore::set_language(const QString& lang) {
        mAppearance->setLanguage(lang);
    }

    QString CLoafCore::available_languages() const {
        return mAppearance->availableLanguages();
    }

    bool CLoafCore::language_overridden_by_env() const {
        return mAppearance->languageOverriddenByEnv();
    }

    QString CLoafCore::imported_admin_font_family() const {
        return mAppearance->importedAdminFontFamily();
    }

    double CLoafCore::imported_admin_font_factor() const {
        return mAppearance->importedAdminFontFactor();
    }

    void CLoafCore::set_pc_custom_name(const QString& name) {
        mAppearance->setPcCustomName(name);
    }

    QString CLoafCore::resolve_icon(const QString& source, const QString& name) const {
        return mAppearance->resolveIcon(source, name);
    }

    QString CLoafCore::icon_themes_json() const {
        return mAppearance->iconThemesJson();
    }

    QString CLoafCore::theme_icon_names_json(const QString& theme) const {
        return mAppearance->themeIconNamesJson(theme);
    }

    QString CLoafCore::set_custom_icon_spec(const QString& path, const QString& specJson) {
        return mAppearance->setCustomIconSpec(path, specJson);
    }

    void CLoafCore::clear_custom_icon(const QString& path) {
        mAppearance->clearCustomIcon(path);
    }

    void CLoafCore::load_places() {
        mPlaces->loadPlaces();
    }

    QString CLoafCore::all_places_json() const {
        return mPlaces->allPlacesJson();
    }

    void CLoafCore::add_bookmark(const QString& path) {
        mPlaces->addBookmark(path);
    }

    void CLoafCore::remove_bookmark(const QString& path) {
        mPlaces->removeBookmark(path);
    }

    bool CLoafCore::is_bookmarked(const QString& path) const {
        return mPlaces->isBookmarked(path);
    }

    void CLoafCore::edit_place(const QString& id, const QString& name, const QString& path) {
        mPlaces->editPlace(id, name, path);
    }

    void CLoafCore::move_place(const QString& id, int targetIdx) {
        mPlaces->movePlace(id, targetIdx);
    }

    void CLoafCore::set_place_hidden(const QString& id, bool hidden) {
        mPlaces->setPlaceHidden(id, hidden);
    }

    void CLoafCore::reset_places() {
        mPlaces->resetPlaces();
    }

    QString CLoafCore::user_dir(const QString& key) const {
        return mPlaces->userDir(key);
    }

    void CLoafCore::refresh_frequent_dirs() {
        mPlaces->refreshFrequentDirs();
    }

    void CLoafCore::load_drives() {
        mDriveController->loadDrives();
    }

    void CLoafCore::mount_drive(const QString& device) {
        mDriveController->mountDrive(device);
    }

    void CLoafCore::mount_image(const QString& path) {
        mDriveController->mountImage(path);
    }

    void CLoafCore::unmount_drive(const QString& device) {
        mDriveController->unmountDrive(device);
    }

    void CLoafCore::eject_drive(const QString& disk) {
        mDriveController->ejectDrive(disk);
    }

    void CLoafCore::unlock_drive(const QString& device, const QString& password, bool remember) {
        mDriveController->unlockDrive(device, password, remember);
    }

    void CLoafCore::lock_drive(const QString& cryptDevice) {
        mDriveController->lockDrive(cryptDevice);
    }

    void CLoafCore::rename_drive(const QString& device, const QString& label) {
        mDriveController->renameDrive(device, label);
    }

    bool CLoafCore::is_disk_image_file(const QString& path) const {
        return CDiskImageService::isDiskImagePath(path.toStdString());
    }

    bool CLoafCore::is_direct_mount_image_file(const QString& path) const {
        return CDiskImageService::isDirectMountImagePath(path.toStdString());
    }

    bool CLoafCore::is_flashable_image_file(const QString& path) const {
        return CUsbFlashService::isFlashableImagePath(path.toStdString());
    }

    void CLoafCore::refresh_flash_targets() {
        mUsbFlash->refreshTargets();
    }

    void CLoafCore::probe_flash_image(const QString& path) {
        mUsbFlash->probeImage(path);
    }

    void CLoafCore::start_usb_flash(const QString& imagePath, const QString& targetDevice, bool verify, bool ejectAfter) {
        mUsbFlash->startFlash(imagePath, targetDevice, verify, ejectAfter);
    }

    void CLoafCore::cancel_usb_flash() {
        mUsbFlash->cancelFlash();
    }

    void CLoafCore::reset_usb_flash_state() {
        mUsbFlash->resetState();
    }

    void CLoafCore::refresh_format_targets() {
        mDiskFormat->refreshTargets();
    }

    QString CLoafCore::validate_format_label(const QString& fsType, const QString& label) const {
        return mDiskFormat->validateLabel(fsType, label);
    }

    void CLoafCore::start_disk_format(const QString& scope, const QString& targetDevice, const QString& partitionTable, const QString& fsType, const QString& label, bool eraseZero,
                                      bool encryptLuks2, const QString& passphrase, bool remountAfter) {
        mDiskFormat->startFormat(scope, targetDevice, partitionTable, fsType, label, eraseZero, encryptLuks2, passphrase, remountAfter);
    }

    void CLoafCore::cancel_disk_format() {
        mDiskFormat->cancelFormat();
    }

    void CLoafCore::reset_disk_format_state() {
        mDiskFormat->resetState();
    }

    void CLoafCore::transfer(const QString& pathsJson, const QString& destDir, const QString& mode, const QString& resolution) {
        mFileOps->transfer(pathsJson, destDir, mode, resolution);
    }

    QString CLoafCore::check_conflicts(const QString& pathsJson, const QString& destDir) const {
        return mFileOps->checkConflicts(pathsJson, destDir);
    }

    void CLoafCore::trash_items(const QString& pathsJson) {
        mFileOps->trashItems(pathsJson);
    }

    void CLoafCore::delete_items(const QString& pathsJson) {
        mFileOps->deleteItems(pathsJson);
    }

    void CLoafCore::restore_items(const QString& pathsJson) {
        mFileOps->restoreItems(pathsJson);
    }

    void CLoafCore::empty_trash() {
        mFileOps->emptyTrash();
    }

    QString CLoafCore::create_folder(const QString& parentDir, const QString& name) {
        return mFileOps->createFolder(parentDir, name);
    }

    QString CLoafCore::create_file(const QString& parentDir, const QString& name) {
        return mFileOps->createFile(parentDir, name);
    }

    QString CLoafCore::create_from_template(const QString& templatePath, const QString& destDir) {
        return mFileOps->createFromTemplate(templatePath, destDir);
    }

    void CLoafCore::start_create_from_template(const QString& templatePath, const QString& destDir) {
        mFileOps->startCreateFromTemplate(templatePath, destDir);
    }

    QString CLoafCore::create_symlink(const QString& target, const QString& linkPath) {
        return mFileOps->createSymlink(target, linkPath);
    }

    QString CLoafCore::rename_item(const QString& path, const QString& newName) {
        return mFileOps->renameItem(path, newName);
    }

    QString CLoafCore::batch_rename(const QString& pairsJson) {
        return mFileOps->batchRename(pairsJson);
    }

    void CLoafCore::undo() {
        mFileOps->undo();
    }

    void CLoafCore::redo() {
        mFileOps->redo();
    }

    void CLoafCore::cancel_operation(qint64 opId) {
        mOperationTracker->cancel(opId);
    }

    void CLoafCore::compress(const QString& pathsJson, const QString& format, const QString& password) {
        mArchive->compress(pathsJson, format, password);
    }

    void CLoafCore::extract(const QString& archivePath, bool intoSubfolder, const QString& password) {
        mArchive->extract(archivePath, intoSubfolder, password);
    }

    bool CLoafCore::is_archive_file(const QString& path) const {
        return mArchive->isArchiveFile(path);
    }

    void CLoafCore::set_starred(const QString& pathsJson, bool on) {
        mFileOps->setStarred(pathsJson, on);
    }

    QString CLoafCore::set_permissions(const QString& path, int mode, bool recursive) {
        return mFileOps->setPermissions(path, mode, recursive);
    }

    void CLoafCore::start_set_permissions(const QString& path, int mode, bool recursive) {
        mFileOps->startSetPermissions(path, mode, recursive);
    }

    QVariantMap CLoafCore::probe_path(const QString& path) const {
        return mFileInspection->probePath(path);
    }

    QString CLoafCore::get_item_info(const QString& path) const {
        return mFileInspection->itemInfo(path);
    }

    QString CLoafCore::guess_quick_look_kind(const QString& path) const {
        return mFileInspection->guessQuickLookKind(path);
    }

    QString CLoafCore::quick_look(const QString& path) const {
        return mFileInspection->quickLook(path);
    }

    void CLoafCore::start_quick_look(const QString& path) {
        mFileInspection->startQuickLook(path);
    }

    void CLoafCore::start_quick_look_link(const QString& sourcePath, const QString& target) {
        mFileInspection->startQuickLookLink(sourcePath, target);
    }

    void CLoafCore::start_dir_size(const QString& key, const QString& pathsJson) {
        mFileInspection->startDirSize(key, pathsJson);
    }

    bool CLoafCore::is_disk_usage_supported(const QString& path) const {
        return mDiskUsage->isSupported(path);
    }

    int CLoafCore::start_disk_usage(const QString& path) {
        return mDiskUsage->startScan(path);
    }

    void CLoafCore::cancel_disk_usage() {
        mDiskUsage->cancel();
    }

    QString CLoafCore::focus_disk_usage(int scanId, int nodeId) const {
        return mDiskUsage->focusNode(scanId, nodeId);
    }

    void CLoafCore::start_item_details(const QString& path) {
        mFileInspection->startItemDetails(path);
    }

    QString CLoafCore::complete_path(const QString& input, bool showHidden) const {
        return QString::fromStdString(completePath(input.toStdString(), showHidden));
    }

    void CLoafCore::copy_text(const QString& text) const {
        CNativeBridge::instance()->setClipboardText(text);
    }

    void CLoafCore::open_item(const QString& path) {
        mAppLaunch->openItem(path);
    }

    void CLoafCore::open_uri(const QString& uri) {
        mAppLaunch->openUri(uri);
    }

    QString CLoafCore::open_with_apps(const QString& path) const {
        return mAppLaunch->openWithApps(path, mAppearance->iconTheme());
    }

    QString CLoafCore::open_with_data(const QString& path) const {
        return mAppLaunch->openWithData(path, mAppearance->iconTheme());
    }

    QString CLoafCore::all_open_with_apps() const {
        return mAppLaunch->allOpenWithApps(mAppearance->iconTheme());
    }

    QString CLoafCore::apps_for_mime(const QString& mime) const {
        return mAppLaunch->appsForMime(mime, mAppearance->iconTheme());
    }

    QString CLoafCore::default_app_for(const QString& path) const {
        return mAppLaunch->defaultAppFor(path);
    }

    QString CLoafCore::user_default_app_for_mime(const QString& mime) const {
        return mAppLaunch->userDefaultAppForMime(mime);
    }

    void CLoafCore::set_default_app(const QString& path, const QString& appId) {
        mAppLaunch->setDefaultApp(path, appId);
    }

    void CLoafCore::set_default_mime_app(const QString& mime, const QString& appId) {
        mAppLaunch->setDefaultMimeApp(mime, appId);
    }

    void CLoafCore::clear_default_mime_app(const QString& mime) {
        mAppLaunch->clearDefaultMimeApp(mime);
    }

    QString CLoafCore::used_mime_types() const {
        return mAppLaunch->usedMimeTypes();
    }

    void CLoafCore::open_with_app(const QString& pathsJson, const QString& appId) {
        mAppLaunch->openWithApp(pathsJson, appId);
    }

    void CLoafCore::run_executable(const QString& path) {
        mAppLaunch->runExecutable(path);
    }

    bool CLoafCore::is_runnable(const QString& path) const {
        return mAppLaunch->isRunnable(path);
    }

    void CLoafCore::run_custom_command(const QString& command, const QString& targetPath) {
        mAppLaunch->runCustomCommand(command, targetPath);
    }

    void CLoafCore::open_terminal(const QString& dir) {
        mAppLaunch->openTerminal(dir);
    }

    QString CLoafCore::available_terminal_options_json() const {
        return mAppLaunch->availableTerminalOptionsJson(mAppearance->iconTheme());
    }

    void CLoafCore::open_new_window(const QString& path) {
        mAppLaunch->openNewWindow(path);
    }

    void CLoafCore::open_as_admin(const QString& path, const QString& fontFamily, double fontFactor) {
        mAppLaunch->openAsAdmin(path, fontFamily, fontFactor, mAppearance->wallpaperColorsJson(), mAppearance->isDark(), mPlaces->placesJson());
    }

    QString CLoafCore::templates_json() const {
        return mAppLaunch->templatesJson();
    }

    QString CLoafCore::scripts_json() const {
        return mAppLaunch->scriptsJson();
    }

    void CLoafCore::run_script(const QString& scriptPath, const QString& currentDir, const QString& selectedJson) {
        mAppLaunch->runScript(scriptPath, currentDir, selectedJson);
    }

    void CLoafCore::preview_mtp(const QString& path) {
        mAppLaunch->previewMtp(path);
    }

    void CLoafCore::preview_adb(const QString& path) {
        mAppLaunch->previewAdb(path);
    }

    QString CLoafCore::save_network_profile(const QString& id, const QString& protocol, const QString& name, const QString& server, const QString& share, const QString& username,
                                            const QString& domain, int port, bool ssl) {
        return mNetwork->saveProfile(id, protocol, name, server, share, username, domain, port, ssl);
    }

    QString CLoafCore::save_rclone_profile(const QString& id, const QString& name, const QString& remote, const QString& subpath, const QString& vfsCacheMode) {
        return mNetwork->saveRcloneProfile(id, name, remote, subpath, vfsCacheMode);
    }

    void CLoafCore::remove_network_profile(const QString& id) {
        mNetwork->removeProfile(id);
    }

    void CLoafCore::connect_network(const QString& id, const QString& password, bool remember) {
        mNetwork->connectProfile(id, password, remember);
    }

    void CLoafCore::connect_network_auth(const QString& id, const QString& password, bool remember, bool asGuest) {
        mNetwork->connectProfileWithAuth(id, password, remember, asGuest);
    }

    void CLoafCore::connect_network_trust_host_key(const QString& id, const QString& password, bool remember) {
        mNetwork->connectProfileTrustHostKey(id, password, remember);
    }

    void CLoafCore::disconnect_network(const QString& id) {
        mNetwork->disconnectProfile(id);
    }

    void CLoafCore::refresh_smb_discovery() {
        mNetwork->refreshSmbDiscovery();
    }

    void CLoafCore::set_smb_discovery_enabled(bool enabled) {
        mNetwork->setSmbDiscoveryEnabled(enabled);
    }

    void CLoafCore::add_smb_discovered(const QString& server, const QString& share) {
        mNetwork->addSmbDiscovered(server, share);
    }

    void CLoafCore::ignore_smb_server(const QString& server) {
        mNetwork->ignoreSmbServer(server);
    }

    void CLoafCore::unignore_smb_server(const QString& server) {
        mNetwork->unignoreSmbServer(server);
    }

    void CLoafCore::refresh_rclone_remotes() {
        mNetwork->refreshRcloneRemotes();
    }

    QString CLoafCore::add_rclone_remote(const QString& remoteName, const QString& remoteType) {
        return mNetwork->addRcloneRemote(remoteName, remoteType);
    }

    void CLoafCore::start_share(const QString& pathsJson) {
        mShareController->startShare(pathsJson);
    }

    void CLoafCore::cancel_share(const QString& shareId) {
        mShareController->cancelShare(shareId);
    }

    QString CLoafCore::list_shares_json() const {
        return mShareController->listSharesJson();
    }

    QString CLoafCore::share_links_json(const QString& shareId) const {
        return mShareController->shareLinksJson(shareId);
    }

    bool CLoafCore::is_cloudflared_installed() const {
        return mShareController->isCloudflaredInstalled();
    }

    void CLoafCore::install_cloudflared() {
        mShareController->installCloudflared();
    }

    void CLoafCore::release_heap() const {
        CThumbnailProvider::clearMemoryCache();
        CDocumentPageProvider::clearMemoryCache();
        releaseUnusedHeap();
    }

} // namespace loaf
