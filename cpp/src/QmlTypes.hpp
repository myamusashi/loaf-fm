#pragma once

#include "core/LoafCore.hpp"
#include "desktop/NativeBridge.hpp"
#include "fs/file/PaneModel.hpp"
#include "graphics/DiskUsageChartItem.hpp"
#include "graphics/qr/CodeItem.hpp"
#include "graphics/SelectionOverlayItem.hpp"
#include "terminal/TerminalController.hpp"
#include "terminal/TerminalViewItem.hpp"
#include "ui/AppPreferences.hpp"
#include "ui/BatchRenameModel.hpp"
#include "ui/ContextMenuController.hpp"
#include "ui/DiskUsageViewController.hpp"
#include "ui/KeymapRegistry.hpp"
#include "ui/ListColumnsController.hpp"
#include "ui/LoafFormat.hpp"
#include "ui/PcDashboardController.hpp"
#include "ui/PickerController.hpp"
#include "ui/PropertiesController.hpp"
#include "ui/SessionController.hpp"
#include "ui/sidebar/Model.hpp"
#include "ui/sidebar/Preferences.hpp"
#include "ui/ThemePalette.hpp"
#include "ui/ViewPrefsController.hpp"

#include "qqmlengine.h"
#include "qqmlintegration.h"

namespace loaf {

    struct SLoafFormatForeign {
        Q_GADGET
        QML_FOREIGN(CLoafFormat)
        QML_NAMED_ELEMENT(LoafFormat)
        QML_SINGLETON

      public:
        static CLoafFormat* create(QQmlEngine* qmlEngine, QJSEngine* jsEngine) {
            return CLoafFormat::create(qmlEngine, jsEngine);
        }
    };

    struct SKeymapRegistryForeign {
        Q_GADGET
        QML_FOREIGN(CKeymapRegistry)
        QML_NAMED_ELEMENT(KeymapRegistry)
        QML_SINGLETON

      public:
        static CKeymapRegistry* create(QQmlEngine* qmlEngine, QJSEngine* jsEngine) {
            return CKeymapRegistry::create(qmlEngine, jsEngine);
        }
    };

    struct SThemePaletteForeign {
        Q_GADGET
        QML_FOREIGN(CThemePalette)
        QML_NAMED_ELEMENT(ThemePalette)
        QML_SINGLETON

      public:
        static CThemePalette* create(QQmlEngine* qmlEngine, QJSEngine* jsEngine) {
            return CThemePalette::create(qmlEngine, jsEngine);
        }
    };

    struct SBatchRenameModelForeign {
        Q_GADGET
        QML_FOREIGN(CBatchRenameModel)
        QML_NAMED_ELEMENT(BatchRenameModel)
    };

    struct SPropertiesControllerForeign {
        Q_GADGET
        QML_FOREIGN(CPropertiesController)
        QML_NAMED_ELEMENT(PropertiesController)
    };

    struct SDiskUsageViewControllerForeign {
        Q_GADGET
        QML_FOREIGN(CDiskUsageViewController)
        QML_NAMED_ELEMENT(DiskUsageViewController)
    };

    struct SPcDashboardControllerForeign {
        Q_GADGET
        QML_FOREIGN(CPcDashboardController)
        QML_NAMED_ELEMENT(PcDashboardController)
    };

    struct SPickerControllerForeign {
        Q_GADGET
        QML_FOREIGN(CPickerController)
        QML_NAMED_ELEMENT(PickerController)
    };

    struct SSidebarPreferencesForeign {
        Q_GADGET
        QML_FOREIGN(CSidebarPreferences)
        QML_NAMED_ELEMENT(SidebarPreferences)
    };

    struct SAppPreferencesForeign {
        Q_GADGET
        QML_FOREIGN(CAppPreferences)
        QML_NAMED_ELEMENT(AppPreferences)
    };

    struct SSidebarModelForeign {
        Q_GADGET
        QML_FOREIGN(CSidebarModel)
        QML_NAMED_ELEMENT(SidebarModel)
    };

    struct SViewPrefsControllerForeign {
        Q_GADGET
        QML_FOREIGN(CViewPrefsController)
        QML_NAMED_ELEMENT(ViewPrefsController)
    };

    struct SContextMenuControllerForeign {
        Q_GADGET
        QML_FOREIGN(CContextMenuController)
        QML_NAMED_ELEMENT(ContextMenuController)
    };

    struct SSessionControllerForeign {
        Q_GADGET
        QML_FOREIGN(CSessionController)
        QML_NAMED_ELEMENT(SessionController)
    };

    struct SListColumnsControllerForeign {
        Q_GADGET
        QML_FOREIGN(CListColumnsController)
        QML_NAMED_ELEMENT(ListColumnsController)
    };

    struct SLoafCoreForeign {
        Q_GADGET
        QML_FOREIGN(CLoafCore)
        QML_NAMED_ELEMENT(LoafCore)
    };

    struct SLoafEngineForeign {
        Q_GADGET
        QML_FOREIGN(CFilePaneModel)
        QML_NAMED_ELEMENT(LoafEngine)
    };

    struct SNativeBridgeForeign {
        Q_GADGET
        QML_FOREIGN(CNativeBridge)
        QML_NAMED_ELEMENT(NativeBridge)
        QML_SINGLETON

      public:
        static CNativeBridge* create(QQmlEngine* qmlEngine, QJSEngine* jsEngine) {
            return CNativeBridge::create(qmlEngine, jsEngine);
        }
    };

    struct SQrCodeItemForeign {
        Q_GADGET
        QML_FOREIGN(CQrCodeItem)
        QML_NAMED_ELEMENT(QrCodeView)
    };

    struct SSelectionOverlayItemForeign {
        Q_GADGET
        QML_FOREIGN(CSelectionOverlayItem)
        QML_NAMED_ELEMENT(SelectionOverlay)
    };

    struct SDiskUsageChartItemForeign {
        Q_GADGET
        QML_FOREIGN(CDiskUsageChartItem)
        QML_NAMED_ELEMENT(DiskUsageChartItem)
    };

    struct STerminalControllerForeign {
        Q_GADGET
        QML_FOREIGN(terminal::CTerminalController)
        QML_NAMED_ELEMENT(TerminalController)
    };

    struct STerminalViewItemForeign {
        Q_GADGET
        QML_FOREIGN(terminal::CTerminalViewItem)
        QML_NAMED_ELEMENT(TerminalViewItem)
    };

} // namespace loaf
