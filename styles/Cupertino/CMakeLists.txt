# iOS 26 look; what is not here comes from Qt's iOS style
set_source_files_properties(Ios.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_library(CupertinoStyle STATIC)
qt_add_qml_module(CupertinoStyle
    URI Cupertino
    VERSION 1.0
    CLASS_NAME CupertinoPlugin
    IMPORTS QtQuick.Controls.iOS
    QML_FILES
        ApplicationWindow.qml
        Button.qml
        ComboBox.qml
        Dialog.qml
        DialogButtonBox.qml
        Drawer.qml
        Frame.qml
        GlassPanel.qml
        GroupBox.qml
        Ios.qml
        ItemDelegate.qml
        Menu.qml
        MenuItem.qml
        Popup.qml
        ProgressBar.qml
        Slider.qml
        Switch.qml
        SymbolLabel.qml
        TabBar.qml
        TabButton.qml
        TextArea.qml
        TextField.qml
        ToolBar.qml
        ToolButton.qml
        ToolTip.qml
)
target_link_libraries(CupertinoStyle PRIVATE Qt6::Quick Qt6::QuickControls2)
