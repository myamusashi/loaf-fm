#pragma once

#include "qjsonobject.h"
#include "qstring.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace loaf {

    // Compile-time checked localization keys matching qml/Messages.qml.
    // Wire string is derived via C++26 reflection: FirstWord + "." + kebab(Rest).
    enum class EMessageKey {
        InfoNoPreview,
        InfoMissing,
        InfoFolderItems,
        InfoArchiveFiles,
        InfoEncryptedArchive,
        InfoPressEnter,
        InfoBinaryFile,
        DriveRoot,
        DriveVolume,
        NameEmpty,
        NameReserved,
        NameSlash,
        NameInvalid,
        NameTooLong,
        PlaceHome,
        PlacePc,
        PlaceRecent,
        PlaceStarred,
        PlaceTrash,
        NotifyCancelled,
        NotifyBookmarkAdded,
        NotifyFolderMissing,
        NotifySmbMissing,
        NotifyKeyringError,
        NotifyNoAppForFile,
        NotifyAppMissing,
        NotifyAppStartError,
        NotifyAppDefaultSet,
        NotifyCmdError,
        NotifyScriptError,
        NotifyPkexecMissing,
        NotifyMtpNoTrash,
        NotifyAlreadyExists,
        NotifyCreateError,
        NotifyReadOnly,
        NotifyShareReadOnly,
        NotifyWriteForbidden,
        NotifyRenamed,
        NotifyCloudflaredInstalled,
        NotifyCloudflaredInstallFailed,
        OpSmbDisconnecting,
        OpSmbConnecting,
        OpMtpDownloading,
        OpOpeningMember,
        OpMtpPreviewing,
        OpMtpTransferring,
        OpMoving,
        OpCopying,
        OpLinking,
        OpTrashing,
        OpDeletingPhone,
        OpDeleting,
        OpRestoring,
        OpEmptyingTrash,
        OpCompressing,
        OpExtracting,
        OpMtpCreating,
        OpMtpRenaming,
        OutcomeSmbConnected,
        OutcomeMtpOpened,
        OutcomeMtpTransferComplete,
        OutcomeTrashed,
        OutcomeMtpDeleted,
        OutcomeDeleted,
        OutcomeDeleteErr,
        OutcomeRestored,
        OutcomeTrashEmptied,
        OutcomeTrashPartialErr,
        OutcomeCreatedArchive,
        OutcomeArchiveCreateErr,
        OutcomeExtracted,
        OutcomeExtractedPartly,
        OutcomeExtractErr,
        OutcomeMtpCreated,
        OutcomeMtpRenamed,
        OutcomeMoved,
        OutcomeCopied,
        OutcomeLinked,
        OutcomeTransferFailed,
        PaneErrorPermission,
        PaneErrorNotfound,
        ArchiveErrorPassword,
        ArchiveErrorMissingTool,
        ArchiveErrorCancelled,
        ArchiveErrorEmpty,
        ArchiveErrorNotArchive,
        ArchiveErrorNotFound,
        ShareErrorToolMissing,
        ShareErrorDownloadFailed,
        ShareErrorNoFiles,
        ShareErrorCloudflaredMissing,
        ShareErrorNoUrl,
        ShareErrorNoNetwork,
        ShareErrorTimeout,
        TrashErrorNoUsable,
        TrashErrorAlready,
        TrashErrorUnsafe,
        ListJoin,
        OutcomeRestoreFailed,
        OutcomeRestoreNoRecord,
        OutcomeRestoreItemFailed,
        OutcomeItemFailed,
        OutcomeArchiveCreateFailed,
        OutcomeRenameDuplicate,
        OutcomeRenameExists,
        OutcomeRenameNoParent,
        OutcomeRenameInvalidList,
        OutcomeExistsAgain,
        NotifyUndoing,
        NotifyRedoing,
        NotifyUndone,
        NotifyRedone,
        NotifyUndoFailed,
        NotifyRedoFailed,
        OpMounting,
        OpUnmounting,
        OpEjecting,
        OpUnlocking,
        OpLocking,
        OpRenamingDrive,
        OutcomeRestoredRenamed,
        OutcomeRestoreFailedRenamed,
        OutcomeTransferredSkipped,
        OutcomeSkippedOnly,
        OutcomeInsideItself,
        NetworkErrorGioMissing,
        NetworkErrorMountFailed,
        NetworkErrorFolderNotFound,
        NetworkErrorSmbBackendUnavailable,
        NetworkErrorSmbLocalMountUnavailable,
        DriveErrorBlockOnly,
        DriveErrorUdisksMissing,
        DriveErrorUdisksFailed,
        DriveErrorNoMountpoint,
        DriveErrorRenameBlockOnly,
        DriveErrorGdbusMissing,
        DriveErrorRenameFailed,
        DriveErrorImageNotFound,
        DriveErrorImageNoFilesystem,
        DriveErrorLoopSetupFailed,
        DriveErrorLoopDeleteFailed,
        DriveErrorAuthCancelled,
        DriveErrorDeviceBusy,
        DriveErrorMtpMountFailed,
        DriveErrorMtpUnmountFailed,
        DriveErrorMtpNoMountpoint,
        DriveMtpDevice,
        OutcomeDriveEjected,
        OutcomeImageDetached,
        OutcomeRedoNotInTrash,
        OutcomeVerbMoved,
        OutcomeVerbLinked,
        OutcomeVerbCopied,
        OpDetailProgress,
        OpWritingDrive,
        ShareErrorInstallInProgress,
        ShareErrorCreateBinDir,
        ShareErrorUnsupportedArch,
        ShareErrorMoveBinary,
        ShareErrorCompressionFailed,
        ShareErrorBindPort,
        ShareErrorSpawnCloudflared,
        ShareErrorCaptureStderr,
        ArchiveErrorToolFailed,
        ArchiveErrorUnsupportedFormat,
        NotifyNoTerminal,
        NotifyEmptyExec,
        FsopsErrorCopyIntoSelf,
        FsopsErrorMoveIntoSelf,
        FsopsErrorDestExists,
        FsopsErrorOverlap,
        FsopsErrorSameItem,
        TrashErrorNoFilename,
        TrashErrorNoMountpoint,
        UndoTrash,
        UndoCompress,
        UndoExtract,
        UndoNewFolder,
        UndoNewFile,
        UndoNewDocument,
        UndoRename,
        UndoMove,
        UndoLink,
        UndoCopy,
        MtpErrorParseResponse,
        MtpErrorMissingEntries,
        MtpErrorInvalidFilename,
        MtpErrorInvalidUrl,
        MtpErrorRootMkdir,
        MtpErrorInvalidDirName,
        MtpErrorMkdirFailed,
        MtpErrorRootRename,
        MtpErrorNoParent,
        MtpErrorInvalidRename,
        MtpErrorAlreadyExists,
        MtpErrorRenameFailed,
        MtpErrorRootDelete,
        MtpErrorDeleteFailed,
        MtpErrorRootDownload,
        MtpErrorFileNotFound,
        MtpErrorDirSingleDownload,
        MtpErrorInvalidUtf8,
        MtpErrorDownloadFailed,
        MtpErrorDownloadSize,
        MtpErrorSourceDisappeared,
        MtpErrorCancelledPreserved,
        MtpErrorUnsupportedType,
        MtpErrorSourceChanged,
        MtpErrorNotMtpPath,
        MtpErrorNoLinks,
        MtpErrorRootTransfer,
        MtpErrorStatSource,
        MtpErrorCleanupSource,
        MtpErrorDestNotDir,
        MtpErrorCopyIntoSelf,
        MtpErrorUploadFailed,
        MtpErrorUploadVerify,
        MtpErrorReadDir,
        MtpErrorDownloadIncomplete,
        MtpErrorCreateLocalDir,
        OpFlashingUsb,
        OpVerifyingUsb,
        OutcomeUsbFlashed,
        OutcomeUsbFlashedVerified,
        OutcomeUsbFlashCancelled,
        FlashErrorNotRemovable,
        FlashErrorImageNotFound,
        FlashErrorEmptyImage,
        FlashErrorImageTooLarge,
        FlashErrorMissingTool,
        FlashErrorDecompressFailed,
        FlashErrorWriteFailed,
        FlashErrorVerifyMismatch,
        FlashErrorAlreadyRunning,
        FlashErrorReadOnly,
        OpFormattingDrive,
        OutcomeDriveFormatted,
        OutcomeDriveFormattedMounted,
        OutcomeDriveFormatCancelled,
        FormatErrorNotRemovable,
        FormatErrorReadOnly,
        FormatErrorUnsupportedFs,
        FormatErrorMissingTool,
        FormatErrorInvalidLabel,
        FormatErrorLabelTooLong,
        FormatErrorLabelInvalidChars,
        FormatErrorEncryptionUnsupported,
        FormatErrorPassphraseRequired,
        FormatErrorAlreadyRunning,
        FormatErrorRemountFailed,
        NetworkErrorRcloneMissing,
        NetworkErrorFuseMissing,
        NetworkErrorSftpHostKeyRejected,
        NetworkErrorRcloneMountFailed,
        NetworkErrorRcloneUnmountFailed,
    };

    [[nodiscard]] std::string_view         messageKeyView(EMessageKey key);
    [[nodiscard]] std::string              messageKeyToString(EMessageKey key);
    [[nodiscard]] std::vector<std::string> allMessageKeyStrings();

    struct SMessage;

    using MessageArgVariant = std::variant<std::string, std::size_t, std::shared_ptr<SMessage>>;

    struct SMessage {
        std::uint8_t                   version = 1;
        bool                           isRaw   = false;
        EMessageKey                    keyId   = EMessageKey::InfoNoPreview;
        std::string                    rawText;
        std::vector<MessageArgVariant> args;

        [[nodiscard]] static SMessage  key(EMessageKey key);
        [[nodiscard]] static SMessage  raw(std::string text);
        [[nodiscard]] static SMessage  list(std::vector<SMessage> items);

        template <typename Self>
        auto&& text(this Self&& self, std::string value) {
            if (!self.isRaw)
                self.args.emplace_back(std::move(value));
            return std::forward<Self>(self);
        }

        template <typename Self>
        auto&& count(this Self&& self, std::size_t value) {
            if (!self.isRaw)
                self.args.emplace_back(value);
            return std::forward<Self>(self);
        }

        template <typename Self>
        auto&& nested(this Self&& self, SMessage value) {
            if (!self.isRaw)
                self.args.emplace_back(std::make_shared<SMessage>(std::move(value)));
            return std::forward<Self>(self);
        }

        [[nodiscard]] QJsonObject toJsonObject() const;
        [[nodiscard]] std::string toJsonString() const;
        [[nodiscard]] QString     toQString() const;
    };

} // namespace loaf
