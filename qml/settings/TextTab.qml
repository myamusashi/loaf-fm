import QtQuick
import QtQuick.Layouts
import Loaf.Core
import Loaf.Theme
import Loaf.Components
import Loaf.Components.Loaf as Loaf
import Loaf.Settings.Controls as SettingControls

ColumnLayout {
    id: root

    property string searchQuery: ""

    function matches(keywords) {
        return Search.matches(searchQuery, keywords);
    }

    readonly property bool matchFontChoice: matches(qsTr("font chooser typography typeface opendyslexic dyslexic google flex sans system custom family monospace weight accessibility"))
    readonly property bool matchTextScale: matches("text size font scale scaling accessibility larger zoom")
    readonly property bool matchLanguage: matches(qsTr("language locale translation bahasa indonesia"))

    readonly property int matchCount: (searchQuery && searchQuery.trim().length > 0) ? ((matchFontChoice ? 1 : 0) + (matchTextScale ? 1 : 0) + (matchLanguage ? 1 : 0)) : 0
    readonly property var languageOptions: [
        {
            value: "",
            label: qsTr("System default")
        }
    ].concat(JSON.parse(core.available_languages() || "[]"))

    Layout.fillWidth: true
    spacing: 16

    // Fonts
    SettingControls.Card {
        visible: root.matchFontChoice || root.matchTextScale
        title: qsTr("Fonts")
        subtitle: qsTr("Interface typeface, monospace font, weight and size")
        icon: "text-aa"

        SettingControls.Row {
            visible: root.matchFontChoice
            icon: "text-t"
            title: qsTr("Font chooser")

            Loaf.Segmented {
                segmentWidth: (typeof settingsView !== "undefined" ? settingsView.segmentWidth : 92)
                options: [
                    {
                        value: "system",
                        label: qsTr("System"),
                        shortLabel: qsTr("System")
                    },
                    {
                        value: "google_flex",
                        label: qsTr("Google Flex Sans"),
                        shortLabel: qsTr("Flex")
                    },
                    {
                        value: "opendyslexic",
                        label: qsTr("OpenDyslexic"),
                        shortLabel: qsTr("Dyslexic")
                    },
                    {
                        value: "custom",
                        label: qsTr("Custom"),
                        shortLabel: qsTr("Custom")
                    }
                ]
                value: theme.fontChoice
                onSelected: function (v) {
                    theme.fontChoice = v;
                }
            }
        }

        SettingControls.Row {
            visible: root.matchFontChoice && theme.fontChoice === "custom"
            icon: "text-aa"
            title: qsTr("Custom font family")

            Loaf.Select {
                Layout.preferredWidth: (typeof settingsView !== "undefined" && settingsView.isCompact) ? 180 : 260
                accessibleName: qsTr("Custom font family")
                options: (theme.fontChoice === "custom" && typeof NativeBridge !== "undefined" && NativeBridge) ? [
                    {
                        value: "",
                        label: qsTr("System Default")
                    }
                ].concat(NativeBridge.systemFontFamilies().map(function (f) {
                    return {
                        value: f,
                        label: f
                    };
                })) : [
                    {
                        value: "",
                        label: qsTr("System Default")
                    }
                ]
                value: theme.customFontFamily
                onSelected: function (v) {
                    theme.customFontFamily = v;
                }
            }
        }

        SettingControls.Divider {
            visible: root.matchFontChoice
        }

        SettingControls.Row {
            visible: root.matchFontChoice
            icon: "code"
            title: qsTr("Monospace font")
            subtitle: qsTr("Used for paths, checksums and commands")

            Loaf.Select {
                Layout.preferredWidth: (typeof settingsView !== "undefined" && settingsView.isCompact) ? 180 : 260
                accessibleName: qsTr("Monospace font")
                options: (typeof NativeBridge !== "undefined" && NativeBridge) ? [
                    {
                        value: "",
                        label: qsTr("System Monospace")
                    }
                ].concat(NativeBridge.monospaceFontFamilies().map(function (f) {
                    return {
                        value: f,
                        label: f
                    };
                })) : [
                    {
                        value: "",
                        label: qsTr("System Monospace")
                    }
                ]
                value: theme.monoFontFamily
                onSelected: function (v) {
                    theme.monoFontFamily = v;
                }
            }
        }

        SettingControls.Divider {
            visible: root.matchFontChoice
        }

        SettingControls.Row {
            visible: root.matchFontChoice
            icon: "text-b"
            title: qsTr("Font weight")

            Loaf.Slider {
                Layout.preferredWidth: (typeof settingsView !== "undefined" && settingsView.isCompact) ? 170 : 260
                from: 200
                to: 800
                stepSize: 100
                value: theme.fontWeight
                customValueText: theme.weightName(theme.fontWeight)
                accessibleName: qsTr("Font weight")
                onMoved: function (v) {
                    theme.fontWeight = Math.round(v);
                }
            }
        }

        SettingControls.Divider {
            visible: root.matchFontChoice && root.matchTextScale
        }

        SettingControls.Row {
            visible: root.matchTextScale
            icon: "text-aa"
            title: qsTr("Text scaling")

            Loaf.Slider {
                Layout.preferredWidth: (typeof settingsView !== "undefined" && settingsView.isCompact) ? 170 : 260
                from: 0.85
                to: 1.30
                stepSize: 0.05
                value: theme.fontScaleSetting
                formatPercent: true
                accessibleName: qsTr("Text scaling")
                onMoved: function (v) {
                    theme.fontScaleSetting = v;
                }
            }
        }
    }

    SettingControls.Card {
        visible: root.matchLanguage
        title: qsTr("Language")
        icon: "translate"

        SettingControls.Row {
            visible: true
            icon: "translate"
            title: qsTr("Interface language")
            subtitle: core.language_overridden_by_env() ? qsTr("Set by the LOAF_LANG environment variable") : ""

            Loaf.Select {
                Layout.preferredWidth: (typeof settingsView !== "undefined" && settingsView.isCompact) ? 180 : 260
                accessibleName: qsTr("Language")
                options: root.languageOptions
                value: core.language_overridden_by_env() ? core.effective_language() : theme.language
                enabled: !core.language_overridden_by_env()
                onSelected: function (v) {
                    theme.language = v;
                    core.set_language(v);
                }
            }
        }
    }
}
