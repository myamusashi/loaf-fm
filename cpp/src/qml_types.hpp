#pragma once

#include "core/loaf_core.hpp"
#include "desktop/native_bridge.hpp"
#include "fs/file_pane_model.hpp"
#include "graphics/qr_code_item.hpp"
#include "graphics/selection_overlay_item.hpp"
#include "ui/app_preferences.hpp"
#include "ui/batch_rename_model.hpp"
#include "ui/context_menu_controller.hpp"
#include "ui/keymap_registry.hpp"
#include "ui/list_columns_controller.hpp"
#include "ui/loaf_format.hpp"
#include "ui/pc_dashboard_controller.hpp"
#include "ui/picker_controller.hpp"
#include "ui/properties_controller.hpp"
#include "ui/session_controller.hpp"
#include "ui/sidebar_model.hpp"
#include "ui/sidebar_preferences.hpp"
#include "ui/theme_palette.hpp"
#include "ui/view_prefs_controller.hpp"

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

} // namespace loaf
