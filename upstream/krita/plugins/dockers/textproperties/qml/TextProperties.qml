/*
 *  SPDX-FileCopyrightText: 2024 Wolthera van Hövell tot Westerflier <griffinvalley@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
import QtQuick 2.15
import QtQuick.Controls 2.5
import QtQuick.Layouts 1.12
import org.krita.flake.text 1.0
import org.krita.components 1.0 as Kis

Control {
    id: root;
    anchors.fill: parent;

    property TextPropertiesCanvasObserver canvasObserver: TextPropertiesCanvasObserver {
    };

    Connections {
        target: canvasObserver;
        function onTextPropertyConfigChanged() {updatePropertyVisibilityState()}
        function onTextPropertiesChanged() {setProperties()}

    }

    Kis.WindowFocusChecker {
        id: focusChecker;
        onInFocusChanged: canvasObserver.hasFocus = inFocus;
    }

    property TextPropertyConfigModel configModel : canvasObserver.textPropertyConfig;
    property double canvasDPI: canvasObserver.dpi;
    Kis.ThemedControl {
        id: pal;
    }
    palette: pal.palette;
    background: Rectangle {
        color: palette.window;
    }

    function setProperties() {
        characterPropertyList.updateProperties()
        paragraphPropertyList.updateProperties()
    }

    function updatePropertyVisibilityState() {
        configModel.loadFromConfiguration();
        characterPropertyList.updatePropertyVisibilityState();
        paragraphPropertyList.updatePropertyVisibilityState();
    }

    onCanvasObserverChanged: updatePropertyVisibilityState();
    Component.onCompleted: {
        updatePropertyVisibilityState();
        setProperties();
    }

    property bool advancedFormatting: false;
    readonly property KoSvgTextPropertiesModel quickCharacterModel:
        canvasObserver.characterProperties.enabled && canvasObserver.characterProperties.spanSelection
            ? canvasObserver.characterProperties : canvasObserver.textProperties;

    Button {
        id: modeSwitch;
        anchors.top: parent.top;
        anchors.right: parent.right;
        anchors.left: parent.left;
        text: root.advancedFormatting ? i18n("Show Quick Formatting") : i18n("Show Advanced Formatting");
        onClicked: root.advancedFormatting = !root.advancedFormatting;
    }

    ScrollView {
        id: quickFormatting;
        anchors.top: modeSwitch.bottom;
        anchors.bottom: parent.bottom;
        anchors.right: parent.right;
        anchors.left: parent.left;
        visible: !root.advancedFormatting;
        clip: true;
        contentWidth: availableWidth;

        ColumnLayout {
            width: quickFormatting.availableWidth;
            spacing: 5;

            Button {
                Layout.fillWidth: true;
                visible: canvasObserver.quickTextSwitchAvailable;
                text: canvasObserver.quickTextTransforming ? i18n("Edit Text") : i18n("Move, Rotate, Resize");
                onClicked: canvasObserver.switchQuickTextTool();
            }

            Label {
                Layout.fillWidth: true;
                wrapMode: Text.WordWrap;
                text: canvasObserver.quickTextTransforming
                      ? i18n("Drag inside to move, a handle to resize, or just outside a corner to rotate. Shift keeps proportions.")
                      : !canvasObserver.quickTextEditable ? i18n("Select an editable text object.")
                      : canvasObserver.characterProperties.enabled && canvasObserver.characterProperties.spanSelection
                          ? i18n("Formatting selected characters (alignment applies to the paragraph).")
                          : i18n("Formatting the text object.");
            }

            ColumnLayout {
                Layout.fillWidth: true;
                enabled: canvasObserver.quickTextEditable;
                FontFamily {
                    Layout.fillWidth: true;
                    parentPropertyType: TextPropertyConfigModel.Character;
                    properties: root.quickCharacterModel;
                    dpi: root.canvasDPI;
                    locales: canvasObserver.locales;
                }
                FontSize {
                    Layout.fillWidth: true;
                    parentPropertyType: TextPropertyConfigModel.Character;
                    properties: root.quickCharacterModel;
                    dpi: root.canvasDPI;
                }
                RowLayout {
                    Layout.fillWidth: true;
                    Button {
                        Layout.fillWidth: true;
                        text: i18n("Text Color");
                        onClicked: canvasObserver.chooseQuickFill();
                    }
                    Rectangle {
                        Layout.preferredWidth: 28;
                        Layout.preferredHeight: 24;
                        border.color: root.palette.mid;
                        color: canvasObserver.quickFillIsSolid ? canvasObserver.quickFill : "transparent";
                        // An invalid QColor represents mixed, non-solid or absent fill.
                        visible: canvasObserver.quickFillIsSolid;
                    }
                }
                RowLayout {
                    Layout.fillWidth: true;
                    Button {
                        Layout.fillWidth: true;
                        text: i18n("Outline Color");
                        onClicked: canvasObserver.chooseQuickOutline();
                    }
                    Rectangle {
                        Layout.preferredWidth: 28;
                        Layout.preferredHeight: 24;
                        border.color: root.palette.mid;
                        color: canvasObserver.quickOutlineIsSolid ? canvasObserver.quickOutline : "transparent";
                        visible: canvasObserver.quickOutlineIsSolid;
                    }
                }
                RowLayout {
                    Layout.fillWidth: true;
                    Button {
                        Layout.fillWidth: true;
                        enabled: canvasObserver.quickOutlineWidth >= 0;
                        text: enabled ? i18n("Width: %1 pt", canvasObserver.quickOutlineWidth.toFixed(2))
                                      : i18n("Mixed outline widths");
                        onClicked: canvasObserver.chooseQuickOutlineWidth();
                    }
                    Button {
                        text: i18n("Remove");
                        onClicked: canvasObserver.removeQuickOutline();
                    }
                }
                TextAlign {
                    Layout.fillWidth: true;
                    parentPropertyType: TextPropertyConfigModel.Paragraph;
                    properties: canvasObserver.textProperties;
                    dpi: root.canvasDPI;
                }
            }
        }
    }

    TabBar {
        id: tabs
        visible: root.advancedFormatting;
        anchors.right: parent.right;
        anchors.left: parent.left;
        anchors.top: modeSwitch.bottom;
        Kis.TabButtonBase {
            text: i18nc("@title:tab", "Paragraph")
        }
        Kis.TabButtonBase {
            text: i18nc("@title:tab", "Character")
        }
        Kis.TabButtonBase {
            text: i18nc("@title:tab", "Preset")
        }
    }

    StackLayout {
        visible: root.advancedFormatting;
        currentIndex: tabs.currentIndex;
        anchors.bottom: parent.bottom;
        anchors.right: parent.right;
        anchors.left: parent.left;
        anchors.top: tabs.bottom;

        TextPropertyBaseList {
            id: paragraphPropertyList;
            propertyType: TextPropertyConfigModel.Paragraph;
            configModel: root.configModel;
            canvasDPI: root.canvasDPI;
            locales: canvasObserver.locales;
            propertiesModel: canvasObserver.textProperties;

            onCallPropertyVisibilityConfig: canvasObserver.callModalTextPropertyConfigDialog();
        }

        TextPropertyBaseList {
            id: characterPropertyList;
            propertyType: TextPropertyConfigModel.Character;
            configModel: root.configModel;
            canvasDPI: root.canvasDPI;
            locales: canvasObserver.locales;
            enabled: canvasObserver.characterProperties.enabled;
            propertiesModel: canvasObserver.characterProperties;

            onCallPropertyVisibilityConfig: canvasObserver.callModalTextPropertyConfigDialog();
        }

        ColumnLayout {
            Layout.fillHeight: true;
            Layout.fillWidth: true;
            Item {
                id: topPadding;
                height: Math.floor(spacing/2);
                Layout.fillWidth: true;
            }

            Kis.ResourceView {
                id: presetView;
                resourceType: "css_styles";
                Layout.fillHeight: true;
                Layout.fillWidth: true;

                resourceDelegate: Kis.CssStylePresetDelegate {
                    onResourceDoubleClicked: {
                        canvasObserver.applyPreset(presetView.modelWrapper.currentResource);
                    }
                }
                additionalAddResourceRow: RowLayout {
                    height: implicitHeight;
                    width: parent.width;
                    Layout.alignment: Qt.AlignRight;

                    Item {
                        Layout.fillWidth: true;
                    }

                    ToolButton {
                        text:  i18nc("@label:button", "Add Style Preset");
                        display: AbstractButton.IconOnly;
                        icon.source: "qrc:///light_list-add.svg";
                        icon.color: palette.text;
                        icon.width: 16;
                        icon.height: 16;
                        onClicked: canvasObserver.createNewPresetFromSettings();
                        hoverEnabled: true;
                        ToolTip.text: text;
                        ToolTip.visible: hovered;
                        ToolTip.delay: Qt.styleHints.mousePressAndHoldInterval;
                    }
                    ToolButton {
                        text:  i18nc("@label:button", "Edit Style Preset");
                        display: AbstractButton.IconOnly;
                        icon.source: "qrc:///16_light_edit-rename.svg";
                        icon.color: palette.text;
                        icon.width: 16;
                        icon.height: 16;
                        onClicked: canvasObserver.editPreset(presetView.modelWrapper.currentResource);
                        hoverEnabled: true;
                        Kis.ThemedControl {
                            id: editPalette;
                        }
                        palette: editPalette.palette;

                        enabled: presetView.modelWrapper.currentIndex >= 0;
                        ToolTip.visible: hovered;
                        ToolTip.delay: Qt.styleHints.mousePressAndHoldInterval;
                        ToolTip.text: text;
                    }
                    ToolButton {
                        text:  i18nc("@label:button", "Clone Style Preset");
                        display: AbstractButton.IconOnly;
                        icon.source: "qrc:///light_edit-copy.svg";
                        icon.color: palette.text;
                        icon.width: 16;
                        icon.height: 16;
                        onClicked: canvasObserver.cloneAndEditPreset(presetView.modelWrapper.currentResource);
                        hoverEnabled: true;
                        Kis.ThemedControl {
                            id: cloneButtonPalette;
                        }
                        palette: cloneButtonPalette.palette;

                        enabled: presetView.modelWrapper.currentIndex >= 0;
                        ToolTip.visible: hovered;
                        ToolTip.delay: Qt.styleHints.mousePressAndHoldInterval;
                        ToolTip.text: text;
                    }
                }
            }
        }
    }
}
